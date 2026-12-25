#include "upnp.h"
#ifdef _WIN32 // before SDL.h, which brings in the older half of these
#include <winsock2.h>
#include <ws2tcpip.h>
#endif
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
typedef SOCKET Socket;
#define close_socket closesocket
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int Socket;
#define INVALID_SOCKET (-1)
#define close_socket close
#endif

enum { ANSWER_MS = 2500, STEP_MS = 2000, LEASE = 4 * 60 * 60, PAGE = 1 << 16 };

// One time of asking. The thread and the caller each hold it; the last one frees it.
typedef struct {
  int port;
  char own[64], router[80], address[64];
  SDL_atomic_t state, holders;
  SDL_sem *stop, *done;
} Session;
static Session *s_now;

static void let_go(Session *s) {
  if (!SDL_AtomicDecRef(&s->holders)) return;
  SDL_DestroySemaphore(s->stop);
  SDL_DestroySemaphore(s->done);
  free(s);
}
static bool stopped(const Session *s) { return SDL_SemValue(s->stop) > 0; }

// ---- a few lines of HTTP --------------------------------------------------------------------
typedef struct { char host[64]; int port; char path[384]; } Url;

static bool parse_url(const char *text, Url *u) {
  if (SDL_strncasecmp(text, "http://", 7)) return false;
  text += 7;
  size_t n = strcspn(text, ":/ \r\n");
  if (!n || n >= sizeof u->host) return false;
  memcpy(u->host, text, n);
  u->host[n] = 0;
  text += n;
  u->port = *text == ':' ? atoi(text + 1) : 80;
  text += strcspn(text, "/ \r\n");
  n = strcspn(text, " \r\n<");
  if (n >= sizeof u->path) return false;
  snprintf(u->path, sizeof u->path, "%.*s", (int)n, n ? text : "/");
  if (!n) strcpy(u->path, "/");
  return u->port > 0 && u->port < 65536;
}

static bool ready(Socket s, bool to_write, int ms) {
  fd_set set;
  FD_ZERO(&set);
  FD_SET(s, &set);
  struct timeval wait = {ms / 1000, ms % 1000 * 1000};
  return select((int)s + 1, to_write ? NULL : &set, to_write ? &set : NULL, NULL, &wait) > 0;
}

// Sends a request and reads the answer, headers and all. Routers are slow and some never
// close the line, so every step has a limit and the length they announce is believed.
static bool http(const Url *u, const char *request, char *answer, size_t size) {
  struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons((unsigned short)u->port)};
  if (inet_pton(AF_INET, u->host, &to.sin_addr) != 1) return false; // routers give numbers
  Socket s = socket(AF_INET, SOCK_STREAM, 0);
  if (s == INVALID_SOCKET) return false;
#ifdef _WIN32
  u_long on = 1;
  ioctlsocket(s, FIONBIO, &on);
#else
  fcntl(s, F_SETFL, O_NONBLOCK);
#endif
  connect(s, (struct sockaddr *)&to, sizeof to);
  size_t left = strlen(request), have = 0;
  bool ok = ready(s, true, STEP_MS);
  while (ok && left) {
    int n = (int)send(s, request, (int)left, 0);
    if (n > 0) { request += n; left -= n; }
    else ok = ready(s, true, STEP_MS);
  }
  Uint32 until = SDL_GetTicks() + 2 * STEP_MS;
  while (ok && have + 1 < size && !SDL_TICKS_PASSED(SDL_GetTicks(), until)) {
    if (!ready(s, false, 250)) continue;
    int n = (int)recv(s, answer + have, (int)(size - 1 - have), 0);
    if (n <= 0) break;
    have += n;
    answer[have] = 0;
    const char *body = strstr(answer, "\r\n\r\n"), *length = body ? SDL_strcasestr(answer, "content-length:") : NULL;
    if (length && length < body && have >= (size_t)(body + 4 - answer) + (size_t)atoi(length + 15)) break;
  }
  answer[have] = 0;
  close_socket(s);
  return ok && have > 12;
}

// ---- the router -----------------------------------------------------------------------------
// An address that only means something inside a network. A router has one towards the home, and we
// take orders to no other place; one towards the internet means it is not the last router on the way.
static bool inner(const char *address) {
  unsigned a = 0, b = 0;
  if (sscanf(address, "%u.%u.", &a, &b) != 2) return true;
  return a == 10 || a == 127 || a == 0 || (a == 192 && b == 168) || (a == 172 && b >= 16 && b < 32) || (a == 169 && b == 254)
      || (a == 100 && b >= 64 && b < 128); // the last: shared by a provider among its customers
}

// The services that open ports, the newest first. A router names the one it has in its description.
static const char *const k_services[] = {"urn:schemas-upnp-org:service:WANIPConnection:2", "urn:schemas-upnp-org:service:WANIPConnection:1",
                                         "urn:schemas-upnp-org:service:WANPPPConnection:1"};

// Calls into the network for a router; the answer says where its description is.
static bool find_router(const Session *s, Url *description) {
  static const char *const k_what[] = {"urn:schemas-upnp-org:device:InternetGatewayDevice:1", "urn:schemas-upnp-org:device:InternetGatewayDevice:2",
                                       "urn:schemas-upnp-org:service:WANIPConnection:1", "urn:schemas-upnp-org:service:WANPPPConnection:1"};
  struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons(1900)}, own = {.sin_family = AF_INET};
  inet_pton(AF_INET, "239.255.255.250", &to.sin_addr);
  if (s->router[0]) {
    Url test;
    char text[100];
    snprintf(text, sizeof text, "http://%s/", s->router);
    if (!parse_url(text, &test) || inet_pton(AF_INET, test.host, &to.sin_addr) != 1) return false;
    to.sin_port = htons((unsigned short)test.port);
  }
  Socket sock = socket(AF_INET, SOCK_DGRAM, 0);
  if (sock == INVALID_SOCKET) return false;
  // out of the network card that the game uses, not one of a virtual machine
  if (!s->router[0] && inet_pton(AF_INET, s->own, &own.sin_addr) == 1) {
    bind(sock, (struct sockaddr *)&own, sizeof own);
    setsockopt(sock, IPPROTO_IP, IP_MULTICAST_IF, (const char *)&own.sin_addr, sizeof own.sin_addr);
  }
  bool found = false;
  Uint32 start = SDL_GetTicks();
  for (int round = 0; !found && !stopped(s) && !SDL_TICKS_PASSED(SDL_GetTicks(), start + ANSWER_MS); round++) {
    for (size_t i = 0; i < SDL_arraysize(k_what) && round < 2; i++) { // twice: a call can get lost
      char call[300];
      int n = snprintf(call, sizeof call, "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\nST: %s\r\n\r\n", k_what[i]);
      sendto(sock, call, n, 0, (struct sockaddr *)&to, sizeof to);
    }
    Uint32 until = SDL_GetTicks() + ANSWER_MS / 3;
    while (!found && !SDL_TICKS_PASSED(SDL_GetTicks(), until)) {
      char answer[1500];
      if (!ready(sock, false, 100)) continue;
      int n = (int)recv(sock, answer, sizeof answer - 1, 0);
      if (n <= 0) continue;
      answer[n] = 0;
      const char *where = SDL_strcasestr(answer, "\nlocation:");
      if (!where || !(strstr(answer, "InternetGatewayDevice") || strstr(answer, "WANIPConnection") || strstr(answer, "WANPPPConnection"))) continue;
      where += 10;
      while (*where == ' ') where++;
      found = parse_url(where, description) && inner(description->host);
    }
  }
  close_socket(sock);
  return found;
}

// Reads the description for the service that opens ports and the place that takes its orders.
static bool find_service(const Url *description, Url *control, const char **service) {
  char *page = malloc(PAGE), request[600];
  if (!page) return false;
  snprintf(request, sizeof request, "GET %s HTTP/1.1\r\nHost: %s:%d\r\nConnection: close\r\n\r\n", description->path, description->host, description->port);
  bool ok = false;
  if (http(description, request, page, PAGE))
    for (size_t i = 0; i < SDL_arraysize(k_services) && !ok; i++) {
      const char *type = strstr(page, k_services[i]), *end = type ? strstr(type, "</service>") : NULL;
      const char *url = type ? strstr(type, "<controlURL>") : NULL;
      if (!url || !end || url > end) continue;
      url += 12;
      while (*url == ' ' || *url == '\r' || *url == '\n' || *url == '\t') url++;
      *control = *description;
      if (!SDL_strncasecmp(url, "http://", 7)) ok = parse_url(url, control) && inner(control->host);
      else {
        size_t n = strcspn(url, " \r\n<");
        ok = n > 0 && n + 2 < sizeof control->path;
        if (ok) snprintf(control->path, sizeof control->path, "%s%.*s", *url == '/' ? "" : "/", (int)n, url);
      }
      *service = k_services[i];
    }
  free(page);
  return ok;
}

// One order to the router. true: it did what was asked. answer: what it said, for a value in it.
static bool order(const Url *control, const char *service, const char *what, const char *values, char *answer, size_t size) {
  char body[1200], request[2000], unread[2000];
  if (!answer) { answer = unread; size = sizeof unread; }
  int n = snprintf(body, sizeof body, "<?xml version=\"1.0\"?>\r\n<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
                   "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body><u:%s xmlns:u=\"%s\">%s</u:%s></s:Body></s:Envelope>\r\n",
                   what, service, values, what);
  snprintf(request, sizeof request, "POST %s HTTP/1.1\r\nHost: %s:%d\r\nContent-Type: text/xml; charset=\"utf-8\"\r\nSOAPAction: \"%s#%s\"\r\n"
           "Content-Length: %d\r\nConnection: close\r\n\r\n%s", control->path, control->host, control->port, service, what, n, body);
  return http(control, request, answer, size) && !strncmp(answer, "HTTP/1.", 7) && !strncmp(answer + 8, " 200", 4);
}

static bool open_port(const Url *control, const char *service, const Session *s, int lease) {
  char values[600];
  snprintf(values, sizeof values, "<NewRemoteHost></NewRemoteHost><NewExternalPort>%d</NewExternalPort><NewProtocol>UDP</NewProtocol>"
           "<NewInternalPort>%d</NewInternalPort><NewInternalClient>%s</NewInternalClient><NewEnabled>1</NewEnabled>"
           "<NewPortMappingDescription>Biker Mice Recomp</NewPortMappingDescription><NewLeaseDuration>%d</NewLeaseDuration>",
           s->port, s->port, s->own, lease);
  return order(control, service, "AddPortMapping", values, NULL, 0);
}

static int ask(void *arg) {
  Session *s = arg;
#ifdef _WIN32
  WSADATA wsa;
  bool net = !WSAStartup(MAKEWORD(2, 2), &wsa);
#else
  bool net = true;
#endif
  Url description, control;
  const char *service = NULL;
  bool open = false;
  if (!net || !find_router(s, &description) || !find_service(&description, &control, &service)) SDL_AtomicSet(&s->state, UPNP_NO_ROUTER);
  else if (!stopped(s)) {
    // for some hours, so that a port is not left open for good if this program dies; some routers only know "for good"
    open = open_port(&control, service, s, LEASE) || open_port(&control, service, s, 0);
    char answer[2000] = "";
    if (open && order(&control, service, "GetExternalIPAddress", "", answer, sizeof answer)) {
      const char *a = strstr(answer, "<NewExternalIPAddress>");
      if (a) snprintf(s->address, sizeof s->address, "%.*s", (int)strcspn(a + 22, "< \r\n"), a + 22);
    }
    SDL_AtomicSet(&s->state, !open ? UPNP_REFUSED : s->address[0] && !inner(s->address) ? UPNP_OPEN : UPNP_BEHIND);
  }
  SDL_SemWait(s->stop); // until the game is over
  if (open) {
    char values[200];
    snprintf(values, sizeof values, "<NewRemoteHost></NewRemoteHost><NewExternalPort>%d</NewExternalPort><NewProtocol>UDP</NewProtocol>", s->port);
    order(&control, service, "DeletePortMapping", values, NULL, 0);
  }
#ifdef _WIN32
  if (net) WSACleanup();
#endif
  SDL_SemPost(s->done);
  let_go(s);
  return 0;
}

void upnp_open(int port, const char *own_address, const char *router) {
  upnp_close(false);
  Session *s = calloc(1, sizeof *s);
  if (!s) return;
  s->port = port;
  snprintf(s->own, sizeof s->own, "%s", own_address);
  snprintf(s->router, sizeof s->router, "%s", router ? router : "");
  s->stop = SDL_CreateSemaphore(0);
  s->done = SDL_CreateSemaphore(0);
  SDL_AtomicSet(&s->state, UPNP_ASKING);
  SDL_AtomicSet(&s->holders, 2);
  SDL_Thread *thread = s->stop && s->done ? SDL_CreateThread(ask, "upnp", s) : NULL;
  if (!thread) { SDL_AtomicSet(&s->holders, 1); let_go(s); return; }
  SDL_DetachThread(thread);
  s_now = s;
}

UpnpState upnp_state(char *address, size_t size) {
  UpnpState state = s_now ? (UpnpState)SDL_AtomicGet(&s_now->state) : UPNP_OFF;
  // the thread has written the address before it changed the state
  if (address && size) snprintf(address, size, "%s", state == UPNP_OPEN || state == UPNP_BEHIND ? s_now->address : "");
  return state;
}

void upnp_close(bool wait) {
  Session *s = s_now;
  if (!s) return;
  s_now = NULL;
  SDL_SemPost(s->stop);
  if (wait) SDL_SemWaitTimeout(s->done, ANSWER_MS + 3 * STEP_MS);
  let_go(s);
}
