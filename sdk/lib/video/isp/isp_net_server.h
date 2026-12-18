#ifndef ISP_NET_SERVER_H
#define ISP_NET_SERVER_H

#include "typesdef.h"

#ifdef __cplusplus
extern "C" {
#endif

int isp_net_server_start(uint16 port);
void isp_net_server_stop(void);

#ifdef __cplusplus
}
#endif

#endif
