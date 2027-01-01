#include <stdint.h>
#include <stdatomic.h>
#include "crew.h"

static void (*s_job)(int);
static int s_threads, s_busy;
bool g_crew_in_turn;

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static HANDLE s_go[CREW_MAX + 1], s_done[CREW_MAX + 1];
static SRWLOCK s_lock = SRWLOCK_INIT;

static DWORD WINAPI hand(void *p) {
  int k = (int)(intptr_t)p;
  for (;;) {
    WaitForSingleObject(s_go[k], INFINITE);
    s_job(k);
    SetEvent(s_done[k]);
  }
}
static bool hire(int k) {
  if (!s_go[k]) s_go[k] = CreateEventA(NULL, FALSE, FALSE, NULL);
  if (!s_done[k]) s_done[k] = CreateEventA(NULL, FALSE, FALSE, NULL);
  HANDLE t = s_go[k] && s_done[k] ? CreateThread(NULL, 0, hand, (void *)(intptr_t)k, 0, NULL) : NULL;
  if (t) CloseHandle(t); // they wait until the program ends
  return t;
}
static void begin(int k) { SetEvent(s_go[k]); }
static void end(int k) { WaitForSingleObject(s_done[k], INFINITE); }
void crew_read(void) { AcquireSRWLockShared(&s_lock); }
void crew_read_done(void) { ReleaseSRWLockShared(&s_lock); }
void crew_write(void) { AcquireSRWLockExclusive(&s_lock); }
void crew_write_done(void) { ReleaseSRWLockExclusive(&s_lock); }
#else
#include <pthread.h>
#include <unistd.h>
static pthread_mutex_t s_door = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_go = PTHREAD_COND_INITIALIZER, s_done = PTHREAD_COND_INITIALIZER;
static bool s_wanted[CREW_MAX + 1]; // from the call for work until it is done
static pthread_rwlock_t s_lock = PTHREAD_RWLOCK_INITIALIZER;

static void *hand(void *p) {
  int k = (int)(intptr_t)p;
  for (;;) {
    pthread_mutex_lock(&s_door);
    while (!s_wanted[k]) pthread_cond_wait(&s_go, &s_door);
    pthread_mutex_unlock(&s_door);
    s_job(k);
    pthread_mutex_lock(&s_door);
    s_wanted[k] = false;
    pthread_cond_broadcast(&s_done);
    pthread_mutex_unlock(&s_door);
  }
  return NULL;
}
static bool hire(int k) {
  pthread_t t;
  pthread_attr_t a;
  pthread_attr_init(&a);
  pthread_attr_setstacksize(&a, 8 << 20); // some systems give a thread little
  bool ok = !pthread_create(&t, &a, hand, (void *)(intptr_t)k);
  pthread_attr_destroy(&a);
  if (ok) pthread_detach(t);
  return ok;
}
static void begin(int k) {
  pthread_mutex_lock(&s_door);
  s_wanted[k] = true;
  pthread_cond_broadcast(&s_go);
  pthread_mutex_unlock(&s_door);
}
static void end(int k) {
  pthread_mutex_lock(&s_door);
  while (s_wanted[k]) pthread_cond_wait(&s_done, &s_door);
  pthread_mutex_unlock(&s_door);
}
void crew_read(void) { pthread_rwlock_rdlock(&s_lock); }
void crew_read_done(void) { pthread_rwlock_unlock(&s_lock); }
void crew_write(void) { pthread_rwlock_wrlock(&s_lock); }
void crew_write_done(void) { pthread_rwlock_unlock(&s_lock); }
#endif

bool crew_begin(int n, void (*job)(int)) {
  while (s_threads < n) {
    if (!hire(s_threads + 1)) return false;
    s_threads++;
  }
  s_job = job;
  s_busy = n;
  for (int k = 1; k <= n; k++) {
    begin(k);
    if (g_crew_in_turn) end(k);
  }
  if (g_crew_in_turn) s_busy = 0;
  return true;
}

void crew_end(void) {
  for (int k = 1; k <= s_busy; k++) end(k);
  s_busy = 0;
}

// A single camera can borrow the party workers. While drawing a party
// they already own separate machines, so each draws its whole view.
// Only the caller sets up a batch, before the crew is woken. Workers
// claim ranges until none remain and the caller joins them at the end.
static struct {
  atomic_int next;
  int count, step;
  CrewRange draw;
  const void *context;
} s_batch;

static void draw_ranges(int k) {
  (void)k;
  for (;;) {
    int first = atomic_fetch_add_explicit(&s_batch.next, s_batch.step, memory_order_relaxed);
    if (first >= s_batch.count) return;
    int end = first + s_batch.step;
    s_batch.draw(s_batch.context, first, end < s_batch.count ? end : s_batch.count);
  }
}

void crew_split(int count, int step, CrewRange draw, const void *context) {
  if (s_busy || g_crew_in_turn || count <= step) {
    draw(context, 0, count);
    return;
  }
  static int lanes;
  if (!lanes) {
#ifdef _WIN32
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    lanes = (int)info.dwNumberOfProcessors;
#else
    lanes = (int)sysconf(_SC_NPROCESSORS_ONLN);
#endif
    if (lanes < 1) lanes = 1;
    if (lanes > CREW_MAX + 1) lanes = CREW_MAX + 1;
  }
  atomic_store_explicit(&s_batch.next, 0, memory_order_relaxed);
  s_batch.count = count;
  s_batch.step = step;
  s_batch.draw = draw;
  s_batch.context = context;
  if (lanes == 1 || !crew_begin(lanes - 1, draw_ranges)) {
    draw(context, 0, count);
    return;
  }
  draw_ranges(0);
  crew_end();
}
