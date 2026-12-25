// Asks the router of a home network to send a UDP port to this PC (UPnP, "Internet Gateway
// Device"), so that somebody can join a hosted game over the internet without a change to
// the router by hand. It talks to the router in a thread of its own: routers answer slowly,
// or not at all.
#pragma once
#include <stdbool.h>
#include <stddef.h>

typedef enum {
  UPNP_OFF,
  UPNP_ASKING,    // no answer yet
  UPNP_OPEN,      // the port comes to this PC, and the address the internet sees is known
  UPNP_BEHIND,    // the port comes to this PC, but the router is behind another one, or shares its address
  UPNP_NO_ROUTER, // none answered: it has no UPnP, or that is switched off there
  UPNP_REFUSED    // it answered and did not open the port
} UpnpState;

// own_address: of this PC in its network. router: NULL to look for it in the network; an
// "address:port" to ask instead is for the tests.
void upnp_open(int port, const char *own_address, const char *router);
UpnpState upnp_state(char *address, size_t size); // the router's address towards the internet, "" while not known
void upnp_close(bool wait);                       // gives the port back; wait: until that is done, for a moment
