#include "sys_config.h"
#include "typesdef.h"
#include <csi_kernel.h>
#include "socket_module.h"
#include "lwip/sockets.h"
#include "isp_net_server.h"
#include "hal/isp_tunning.h"

#if ISP_TUNNING_EN

#define ISP_NET_DEFAULT_PORT 9000
#define ISP_NET_HEADER_SIZE 8
#define ISP_NET_MAX_PAYLOAD 4096

static int g_isp_net_server_fd = -1;
/* ISP responses use one shared writer, so only one client is active. */
static volatile int g_isp_net_client_fd = -1;
static volatile uint32 g_isp_net_client_gen = 0;

struct isp_net_client_ctx {
    int fd;
    uint32 gen;
};

static int recv_all(int fd, uint8 *buffer, int length)
{
    int received = 0;
    while (received < length) {
        const int ret = recv(fd, buffer + received, length - received, 0);
        if (ret <= 0)
            return ret;
        received += ret;
    }
    return received;
}

static int send_all(int fd, const uint8 *buffer, int length)
{
    int sent = 0;
    while (sent < length) {
        const int ret = send(fd, buffer + sent, length - sent, 0);
        if (ret <= 0)
            return ret;
        sent += ret;
    }
    return sent;
}

static rt_ssize_t isp_net_write(rt_device_t dev, rt_off_t pos,
                                const void *buffer, rt_size_t size)
{
    const struct isp_net_client_ctx *ctx = (const struct isp_net_client_ctx *)dev;
    const int fd = ctx ? ctx->fd : -1;
    (void)pos;
    if (!ctx || !buffer || !size || fd < 0 ||
        ctx->gen != g_isp_net_client_gen || fd != g_isp_net_client_fd)
        return -1;
    return (rt_ssize_t)send_all(fd, (const uint8 *)buffer, (int)size);
}

static void isp_net_client_task(void *arg)
{
    struct isp_net_client_ctx *ctx = (struct isp_net_client_ctx *)arg;
    const int fd = ctx ? ctx->fd : -1;
    const uint32 gen = ctx ? ctx->gen : 0;
    int recv_timeout_ms = 2000;
    int send_timeout_ms = 2000;
    uint8 header[ISP_NET_HEADER_SIZE];
    uint8 *request = NULL;

    if (fd < 0)
        goto exit;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, (char *)&recv_timeout_ms,
               sizeof(recv_timeout_ms));
    /* Do not let a dead peer hold the ISP command slot forever while a
     * response is being sent. */
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, (char *)&send_timeout_ms,
               sizeof(send_timeout_ms));
    request = (uint8 *)os_malloc_psram(ISP_NET_MAX_PAYLOAD +
                                       ISP_NET_HEADER_SIZE + 2);
    if (!request)
        goto exit;

    while (g_isp_net_client_fd == fd && g_isp_net_client_gen == gen) {
        uint32 payload_len;
        if (recv_all(fd, header, ISP_NET_HEADER_SIZE) <= 0)
            break;
        if (g_isp_net_client_fd != fd || g_isp_net_client_gen != gen)
            break;

        /* Length is the number of uint32 values in the ISP request. */
        payload_len = ((uint32)header[6] |
            ((uint32)header[7] << 8)) << 2;
        if (payload_len > ISP_NET_MAX_PAYLOAD - 2)
            break;
        os_memcpy(request, header, ISP_NET_HEADER_SIZE);
        if (payload_len && recv_all(fd, request + ISP_NET_HEADER_SIZE,
                                    (int)payload_len) <= 0)
            break;
        if (recv_all(fd, request + ISP_NET_HEADER_SIZE + payload_len, 2) <= 0)
            break;
        if (isp_tunning_net_dispatch(request,
                ISP_NET_HEADER_SIZE + payload_len + 2,
                (rt_device_t)ctx, isp_net_write) < 0)
            continue;
    }

exit:
    /* The ISP worker may still hold this context as its response device after
     * the peer closes the socket.  Wait for that serialized command to finish
     * before releasing the context storage. */
    if (ctx && isp_tunning && isp_tunning->device == (rt_device_t)ctx &&
        isp_tunning->transport == ISP_TRANSPORT_NET) {
        os_sema_down(&isp_tunning->cmd_idle, -1);
        os_sema_up(&isp_tunning->cmd_idle);
    }
    if (request)
        os_free_psram(request);
    if (fd >= 0)
        closesocket(fd);
    if (g_isp_net_client_fd == fd && g_isp_net_client_gen == gen)
        g_isp_net_client_fd = -1;
    if (ctx)
        os_free(ctx);
}

static void isp_net_accept_task(void *arg)
{
    const int server_fd = (int)arg;
    while (g_isp_net_server_fd == server_fd) {
        struct sockaddr_in address;
        socklen_t address_len = sizeof(address);
        const int client_fd = accept(server_fd, (struct sockaddr *)&address,
                                     &address_len);
        if (client_fd < 0) {
            os_sleep_ms(10);
            continue;
        }
        if (g_isp_net_client_fd >= 0) {
            ++g_isp_net_client_gen;
            closesocket(g_isp_net_client_fd);
            g_isp_net_client_fd = -1;
        }
        struct isp_net_client_ctx *ctx =
            (struct isp_net_client_ctx *)os_zalloc(sizeof(*ctx));
        if (!ctx) {
            closesocket(client_fd);
            continue;
        }
        ctx->fd = client_fd;
        ctx->gen = ++g_isp_net_client_gen;
        g_isp_net_client_fd = client_fd;
        k_task_handle_t task;
        if (csi_kernel_task_new((k_task_entry_t)isp_net_client_task,
                                "isp_net", (void *)ctx, 10, 0, NULL,
                                1024, &task) != 0) {
            closesocket(client_fd);
            g_isp_net_client_fd = -1;
            os_free(ctx);
        }
    }
}

int isp_net_server_start(uint16 port)
{
    if (g_isp_net_server_fd >= 0)
        return 0;
    if (!port)
        port = ISP_NET_DEFAULT_PORT;
    g_isp_net_server_fd = creat_tcp_socket(port);
    if (g_isp_net_server_fd < 0)
        return -1;
    if (listen(g_isp_net_server_fd, 2) < 0) {
        closesocket(g_isp_net_server_fd);
        g_isp_net_server_fd = -1;
        return -1;
    }
    k_task_handle_t task;
    if (csi_kernel_task_new((k_task_entry_t)isp_net_accept_task,
                            "isp_net_accept", (void *)g_isp_net_server_fd,
                            10, 0, NULL, 2048, &task) != 0) {
        closesocket(g_isp_net_server_fd);
        g_isp_net_server_fd = -1;
        return -1;
    }
    return 0;
}

void isp_net_server_stop(void)
{
    if (g_isp_net_server_fd < 0)
        return;
    closesocket(g_isp_net_server_fd);
    g_isp_net_server_fd = -1;
    if (g_isp_net_client_fd >= 0) {
        ++g_isp_net_client_gen;
        closesocket(g_isp_net_client_fd);
        g_isp_net_client_fd = -1;
    }
}
#endif
