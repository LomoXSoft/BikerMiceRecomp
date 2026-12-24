// Two-player online sessions with rollback.
//
// Both machines start from reset and exchange nothing but pad input. A frame is
// run at once with a guess for the other player's input; when the real input turns
// out to be different, the state is rewound and the frames are run again.
#pragma once
#include "../core/snes.h"

enum { NET_DEFAULT_PORT = 7245 };
typedef enum { NET_OFF, NET_CONNECTING, NET_RUNNING, NET_LOST, NET_DESYNC, NET_REFUSED } NetState;

typedef struct {
  const char *join;      // address of the host, NULL to host
  int port;
  int delay;             // frames of input delay, chosen by the host
  int extra;             // picture settings chosen by the host: they affect machine state
  bool no_sprite_limit;
  u8 *rom;
  int test_loss, test_latency; // percent, milliseconds; for the tests
} NetConfig;

bool net_open(const NetConfig *cfg, char *err, size_t err_size);
void net_close(void);
NetState net_poll(void);         // processes packets; becomes NET_RUNNING once both sides are there
bool net_advance(u16 pad);       // runs one frame; false while waiting for the other side
double net_lead(void);           // frames we are ahead of the other side
int net_frame(void);
int net_player(void);            // 0 = host, 1 = guest
int net_rollbacks(void);
int net_confirmed(void);         // frames for which both inputs are known
bool net_state_hash(int frame, u64 *hash); // of a recent, final frame
