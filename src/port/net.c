#include "net.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../core/widescreen.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET Socket;
#define close_socket closesocket
static u64 now_ms(void) { return GetTickCount64(); }
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int Socket;
#define INVALID_SOCKET (-1)
#define close_socket close
static u64 now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u64)t.tv_sec * 1000 + t.tv_nsec / 1000000; }
#endif

enum {
  MAX_ROLLBACK = 8,       // frames we run ahead without the other side's input
  STATES = MAX_ROLLBACK + 2,
  HISTORY = 256,          // inputs kept, power of two
  MAX_DELAY = 10,
  CHECK_EVERY = 60, CHECKS = 8,
  TIMEOUT_MS = 5000,
  PROTOCOL = 3
};
enum { MSG_HELLO = 1, MSG_WELCOME, MSG_REFUSED, MSG_INPUT, MSG_BYE };
static const u8 k_magic[4] = {'B', 'M', 'N', PROTOCOL};

static NetConfig s_cfg;
static Socket s_sock = INVALID_SOCKET;
static struct sockaddr_storage s_peer;
static socklen_t s_peer_len;
static NetState s_state;
static u32 s_session;
static u64 s_last_recv, s_last_send;
static u8 *s_states;

static int s_frame;                  // next frame to run
static u16 s_local[HISTORY], s_remote[HISTORY], s_used[HISTORY]; // s_used: what we ran with for the other side
static int s_local_count, s_remote_count; // inputs known for frames below
static int s_acked;                  // the other side has our inputs below this frame
static int s_redo;                   // first frame run with a wrong guess, or s_frame
static int s_rollbacks;
static double s_lead, s_their_lead;   // how far each side thinks it is ahead
static struct { int frame; u64 mine, theirs; bool have_mine, have_theirs; } s_check[CHECKS];
static int s_next_check;

// ---- packets ------------------------------------------------------------------------
typedef struct { u8 b[512]; int n; } Packet;
static void put8(Packet *p, u8 v) { if (p->n < (int)sizeof p->b) p->b[p->n] = v; p->n++; }
static void put16(Packet *p, u16 v) { put8(p, (u8)v); put8(p, v >> 8); }
static void put32(Packet *p, u32 v) { put16(p, (u16)v); put16(p, v >> 16); }
static void put64(Packet *p, u64 v) { put32(p, (u32)v); put32(p, (u32)(v >> 32)); }
typedef struct { const u8 *p, *end; bool bad; } Reader;
static u8 get8(Reader *r) { if (r->p >= r->end) { r->bad = true; return 0; } return *r->p++; }
static u16 get16(Reader *r) { u16 l = get8(r); return l | get8(r) << 8; }
static u32 get32(Reader *r) { u32 l = get16(r); return l | (u32)get16(r) << 16; }
static u64 get64(Reader *r) { u64 l = get32(r); return l | (u64)get32(r) << 32; }

static struct { Packet p; u64 due; } s_queue[64]; // simulated latency
static void send_now(const Packet *p) {
  if (s_peer_len) sendto(s_sock, (const char *)p->b, p->n, 0, (struct sockaddr *)&s_peer, s_peer_len);
}
static void send_packet(const Packet *p) {
  s_last_send = now_ms();
  if (s_cfg.test_loss && rand() % 100 < s_cfg.test_loss) return;
  if (!s_cfg.test_latency) { send_now(p); return; }
  for (int i = 0; i < 64; i++)
    if (!s_queue[i].due) { s_queue[i].p = *p; s_queue[i].due = now_ms() + s_cfg.test_latency + rand() % (s_cfg.test_latency / 2 + 1); return; }
}
static void flush_queue(void) {
  for (int i = 0; i < 64; i++)
    if (s_queue[i].due && s_queue[i].due <= now_ms()) { send_now(&s_queue[i].p); s_queue[i].due = 0; }
}
static Packet begin(u8 type) {
  Packet p = {.n = 0};
  for (int i = 0; i < 4; i++) put8(&p, k_magic[i]);
  put8(&p, type);
  put32(&p, s_session);
  return p;
}
static u32 rom_tag(void) { u32 v; memcpy(&v, g_rom + 0x7fdc, 4); return v ^ (u32)g_pal << 31; }
static u32 version_tag(void) {
  u32 h = (u32)snes_state_size();
  for (const char *s = s_cfg.version; s && *s; s++) h = (h ^ (u8)*s) * 16777619u;
  return h;
}

static void send_hello(void) { Packet p = begin(MSG_HELLO); put32(&p, rom_tag()); put32(&p, version_tag()); send_packet(&p); }
static void refuse(NetState why, u32 session, const struct sockaddr_storage *to, socklen_t len) {
  Packet p = {.n = 0};
  for (int i = 0; i < 4; i++) put8(&p, k_magic[i]);
  put8(&p, MSG_REFUSED);
  put32(&p, session);
  put8(&p, (u8)why);
  sendto(s_sock, (const char *)p.b, p.n, 0, (const struct sockaddr *)to, len);
}
static void send_welcome(void) {
  Packet p = begin(MSG_WELCOME);
  put8(&p, (u8)s_cfg.delay); put8(&p, (u8)s_cfg.extra); put8(&p, s_cfg.no_sprite_limit);
  send_packet(&p);
}
static void send_inputs(void) {
  Packet p = begin(MSG_INPUT);
  put32(&p, (u32)s_frame);
  put32(&p, (u32)s_remote_count);
  put16(&p, (u16)(s16)(s_lead * 64));
  int n = s_local_count - s_acked;
  if (n > 64) n = 64;
  put32(&p, (u32)s_acked);
  put8(&p, (u8)n);
  for (int i = 0; i < n; i++) put16(&p, s_local[(s_acked + i) % HISTORY]);
  int newest = -1;
  for (int i = 0; i < CHECKS; i++)
    if (s_check[i].have_mine && (newest < 0 || s_check[i].frame > s_check[newest].frame)) newest = i;
  put32(&p, newest < 0 ? 0 : (u32)s_check[newest].frame);
  put64(&p, newest < 0 ? 0 : s_check[newest].mine);
  send_packet(&p);
}

// ---- desync detection ------------------------------------------------------------------
static int check_slot(int frame) {
  int i = frame / CHECK_EVERY % CHECKS;
  if (s_check[i].frame != frame) { memset(&s_check[i], 0, sizeof s_check[i]); s_check[i].frame = frame; }
  return i;
}
static void compare(int i) {
  if (s_check[i].have_mine && s_check[i].have_theirs && s_check[i].mine != s_check[i].theirs) s_state = NET_DESYNC;
}
static u8 *state_of(int frame) { return s_states + (size_t)(frame % STATES) * snes_state_size(); }
bool net_state_hash(int frame, u64 *hash) { // state before running the frame
  int known = s_remote_count < s_redo ? s_remote_count : s_redo;
  if (frame > known || frame >= s_frame || frame < s_frame - STATES + 1 || frame < 0) return false;
  const u8 *p = state_of(frame);
  u64 h = 1469598103934665603ull, w;
  for (size_t i = 0; i + 8 <= snes_state_size(); i += 8) { memcpy(&w, p + i, 8); h = (h ^ w) * 1099511628211ull; h ^= h >> 29; }
  *hash = h;
  return true;
}
static void make_checks(void) {
  u64 h;
  while (net_state_hash(s_next_check, &h)) {
    int i = check_slot(s_next_check);
    s_check[i].mine = h;
    s_check[i].have_mine = true;
    compare(i);
    s_next_check += CHECK_EVERY;
  }
}

// ---- session ------------------------------------------------------------------------------
static void start(void) {
  wide_configure(s_cfg.rom, s_cfg.extra);
  g_opt.no_sprite_limit = s_cfg.no_sprite_limit;
  snes_reset();
  s_local_count = s_remote_count = s_cfg.delay; // the first frames run without input
  s_state = NET_RUNNING;
}

static void on_input(Reader *r) {
  int frame = (int)get32(r), acked = (int)get32(r), lead = (s16)get16(r), first = (int)get32(r), n = get8(r);
  u16 in[256];
  for (int i = 0; i < n; i++) in[i] = get16(r);
  int check = (int)get32(r);
  u64 hash = get64(r);
  if (r->bad || first < 0 || acked < 0) return;
  if (acked > s_acked && acked <= s_local_count) s_acked = acked;
  if (first < s_remote_count - HISTORY) return;
  for (int i = 0; i < n; i++) {
    int f = first + i;
    if (f != s_remote_count || f >= s_frame + HISTORY / 2) continue;
    s_remote[f % HISTORY] = in[i];
    s_remote_count++;
    if (f < s_redo && s_used[f % HISTORY] != in[i]) s_redo = f;
  }
  // Both sides see the other late by the same latency, so half the difference of
  // the two views is how far one runs ahead.
  s_lead += ((s_frame - frame) - s_lead) * 0.1;
  s_their_lead = lead / 64.0;
  if (check > 0 && check % CHECK_EVERY == 0 && check > s_next_check - CHECK_EVERY * CHECKS) {
    int i = check_slot(check);
    s_check[i].theirs = hash;
    s_check[i].have_theirs = true;
    compare(i);
  }
}

static void on_packet(const u8 *data, int n, const struct sockaddr_storage *from, socklen_t from_len) {
  Reader r = {data, data + n, false};
  for (int i = 0; i < 4; i++) if (get8(&r) != k_magic[i]) return;
  u8 type = get8(&r);
  u32 session = get32(&r);
  if (r.bad) return;
  bool host = !s_cfg.join;
  if (host && type == MSG_HELLO) {
    if (s_state == NET_CONNECTING) {
      u32 rom = get32(&r), version = get32(&r);
      if (r.bad) return;
      if (version != version_tag()) { refuse(NET_OTHER_VERSION, session, from, from_len); return; }
      if (rom != rom_tag()) { refuse(NET_OTHER_REGION, session, from, from_len); return; }
      s_peer = *from;
      s_peer_len = from_len;
      s_session = session;
      start();
      s_last_recv = now_ms();
    }
    if (s_state == NET_RUNNING) {
      if (session == s_session) send_welcome(); // also when the first one got lost
      else refuse(NET_BUSY, session, from, from_len);
    }
    return;
  }
  if (session != s_session || from_len != s_peer_len || memcmp(from, &s_peer, from_len)) return;
  s_last_recv = now_ms();
  if (!host && s_state == NET_CONNECTING && type == MSG_REFUSED) {
    NetState why = (NetState)get8(&r);
    if (why == NET_OTHER_REGION || why == NET_OTHER_VERSION || why == NET_BUSY) s_state = why;
  }
  if (!host && s_state == NET_CONNECTING && type == MSG_WELCOME) {
    int delay = get8(&r), extra = get8(&r), limit = get8(&r);
    if (r.bad || delay > MAX_DELAY || extra > MAX_EXTRA) return;
    s_cfg.delay = delay; s_cfg.extra = extra; s_cfg.no_sprite_limit = limit;
    start();
  }
  if (s_state == NET_RUNNING && type == MSG_INPUT) on_input(&r);
  if (s_state == NET_RUNNING && type == MSG_BYE) s_state = NET_LEFT;
}

bool net_open(const NetConfig *cfg, char *err, size_t err_size) {
  net_close();
  s_cfg = *cfg;
  if (s_cfg.delay < 0) s_cfg.delay = 0;
  if (s_cfg.delay > MAX_DELAY) s_cfg.delay = MAX_DELAY;
#ifdef _WIN32
  WSADATA wsa;
  if (WSAStartup(MAKEWORD(2, 2), &wsa)) { snprintf(err, err_size, "Network is not available"); return false; }
#endif
  srand((unsigned)time(NULL) ^ (unsigned)now_ms());
  s_session = ((u32)rand() << 16) ^ (u32)rand() ^ (u32)time(NULL);
  s_sock = socket(AF_INET, SOCK_DGRAM, 0);
  if (s_sock == INVALID_SOCKET) { snprintf(err, err_size, "Cannot create a socket"); return false; }
#ifdef _WIN32
  u_long on = 1;
  ioctlsocket(s_sock, FIONBIO, &on);
#else
  fcntl(s_sock, F_SETFL, O_NONBLOCK);
#endif
  memset(&s_peer, 0, sizeof s_peer);
  s_peer_len = 0;
  struct sockaddr_in any = {.sin_family = AF_INET, .sin_port = htons(cfg->join ? 0 : (u16)cfg->port)};
  if (bind(s_sock, (struct sockaddr *)&any, sizeof any)) {
    snprintf(err, err_size, "Port %d is already in use", cfg->port);
    net_close();
    return false;
  }
  if (cfg->join) {
    char host[256], port[16];
    snprintf(host, sizeof host, "%s", cfg->join);
    snprintf(port, sizeof port, "%d", cfg->port);
    char *colon = strrchr(host, ':');
    if (colon) { snprintf(port, sizeof port, "%s", colon + 1); *colon = 0; }
    struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_DGRAM}, *res;
    if (getaddrinfo(host, port, &hints, &res)) { snprintf(err, err_size, "Cannot find a PC with this address."); net_close(); return false; }
    memcpy(&s_peer, res->ai_addr, res->ai_addrlen);
    s_peer_len = (socklen_t)res->ai_addrlen;
    freeaddrinfo(res);
  }
  s_states = malloc(STATES * snes_state_size());
  if (!s_states) { snprintf(err, err_size, "Out of memory"); net_close(); return false; }
  s_frame = s_acked = s_redo = s_rollbacks = 0;
  s_lead = s_their_lead = 0;
  s_next_check = CHECK_EVERY;
  memset(s_check, 0, sizeof s_check);
  memset(s_local, 0, sizeof s_local);
  memset(s_remote, 0, sizeof s_remote);
  memset(s_queue, 0, sizeof s_queue);
  s_last_recv = now_ms();
  s_last_send = 0;
  s_state = NET_CONNECTING;
  return true;
}

void net_close(void) {
  if (s_sock != INVALID_SOCKET) {
    if (s_state == NET_RUNNING || (s_state == NET_CONNECTING && s_cfg.join)) {
      Packet p = begin(MSG_BYE);
      for (int i = 0; i < 5; i++) send_now(&p); // if none arrives, the other side notices after TIMEOUT_MS
    }
    close_socket(s_sock);
#ifdef _WIN32
    WSACleanup();
#endif
  }
  s_sock = INVALID_SOCKET;
  free(s_states);
  s_states = NULL;
  s_state = NET_OFF;
}

NetState net_poll(void) {
  if (s_sock == INVALID_SOCKET) return s_state;
  u8 buf[600];
  for (int k = 0; k < 256; k++) {
    struct sockaddr_storage from;
    memset(&from, 0, sizeof from);
    socklen_t len = sizeof from;
    int n = (int)recvfrom(s_sock, (char *)buf, sizeof buf, 0, (struct sockaddr *)&from, &len);
    if (n < 0) {
#ifdef _WIN32
      if (WSAGetLastError() == WSAECONNRESET) continue; // an earlier packet was rejected; not fatal for UDP
#endif
      break;
    }
    on_packet(buf, n, &from, len);
  }
  flush_queue();
  u64 now = now_ms();
  if (s_state == NET_CONNECTING && s_cfg.join && now - s_last_send > 200) send_hello();
  if (s_state == NET_RUNNING) {
    if (now - s_last_send > 30) send_inputs(); // keeps things moving while we wait
    if (now - s_last_recv > TIMEOUT_MS) s_state = NET_LOST;
  }
  return s_state;
}

static void run(int frame) {
  u16 theirs = frame < s_remote_count ? s_remote[frame % HISTORY] : s_remote_count ? s_remote[(s_remote_count - 1) % HISTORY] : 0;
  s_used[frame % HISTORY] = theirs;
  snes_state_save(state_of(frame));
  int me = net_player();
  snes_set_input(me, s_local[frame % HISTORY]);
  snes_set_input(1 - me, theirs);
  snes_run_frame();
}

bool net_advance(u16 pad) {
  if (s_state != NET_RUNNING) return false;
  if (s_redo < s_frame) { // a guess was wrong: go back and run again with what we know now
    int from = s_redo;
    s_redo = s_frame;
    s_rollbacks++;
    snes_state_load(state_of(from), snes_state_size());
    g_opt.skip_render = true;
    for (int f = from; f < s_frame; f++) run(f);
    g_opt.skip_render = false;
    s16 drop[512];
    while (audio_read(drop, 256) > 0) {} // these moments have been heard already
  }
  make_checks();
  if (s_frame - s_remote_count >= MAX_ROLLBACK || s_local_count - s_acked >= 60) return false;
  s_local[s_local_count++ % HISTORY] = pad;
  run(s_frame);
  s_redo = ++s_frame;
  send_inputs();
  return true;
}

double net_lead(void) { return (s_lead - s_their_lead) / 2; }
int net_frame(void) { return s_frame; }
int net_player(void) { return s_cfg.join ? 1 : 0; }
int net_rollbacks(void) { return s_rollbacks; }
int net_confirmed(void) { return s_remote_count; }

bool net_own_address(char *out, size_t size) {
#ifdef _WIN32
  WSADATA wsa;
  if (WSAStartup(MAKEWORD(2, 2), &wsa)) return false;
#endif
  // The system picks the way to a far address, here one that belongs to nobody, and with it our own.
  struct sockaddr_in far_away = {.sin_family = AF_INET, .sin_port = htons(9)}, own;
  socklen_t len = sizeof own;
  inet_pton(AF_INET, "192.0.2.1", &far_away.sin_addr);
  Socket s = socket(AF_INET, SOCK_DGRAM, 0);
  bool ok = s != INVALID_SOCKET && !connect(s, (struct sockaddr *)&far_away, sizeof far_away)
         && !getsockname(s, (struct sockaddr *)&own, &len) && inet_ntop(AF_INET, &own.sin_addr, out, (socklen_t)size);
  if (s != INVALID_SOCKET) close_socket(s);
#ifdef _WIN32
  WSACleanup();
#endif
  return ok;
}
