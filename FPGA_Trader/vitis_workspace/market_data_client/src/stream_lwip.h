#ifndef MARKET_STREAM_LWIP_H
#define MARKET_STREAM_LWIP_H

#include "lwipopts.h"
#undef TCP_WND
#define TCP_WND 16384

#endif
