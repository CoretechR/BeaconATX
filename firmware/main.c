#include <string.h>

#include "bsp/board_api.h"
#include "tusb.h"
#include "pico/stdlib.h"
#include "dhserver.h"
#include "dnserver.h"
#include "lwip/apps/httpd.h"
#include "lwip/init.h"
#include "lwip/timeouts.h"
#include "netif/ethernet.h"
#include "app.h"

#define INIT_IP4(a, b, c, d) { PP_HTONL(LWIP_MAKEU32(a, b, c, d)) }
#define TX_PBUF_QUEUE_LEN 64

static struct netif netif_data;
static struct pbuf *tx_pbuf_queue[TX_PBUF_QUEUE_LEN];
static unsigned int tx_pbuf_head;
static unsigned int tx_pbuf_tail;

uint8_t tud_network_mac_address[6] = {0x02, 0x02, 0x84, 0x6A, 0x96, 0x10};
static const ip4_addr_t ipaddr = INIT_IP4(192, 168, 42, 1);
static const ip4_addr_t netmask = INIT_IP4(255, 255, 255, 0);
static const ip4_addr_t gateway = INIT_IP4(0, 0, 0, 0);

static dhcp_entry_t entries[] = {
    {{0}, INIT_IP4(192, 168, 42, 2), 24 * 60 * 60},
    {{0}, INIT_IP4(192, 168, 42, 3), 24 * 60 * 60},
    {{0}, INIT_IP4(192, 168, 42, 4), 24 * 60 * 60},
};

static const dhcp_config_t dhcp_config = {
    .router = INIT_IP4(0, 0, 0, 0),
    .port = 67,
    .dns = INIT_IP4(192, 168, 42, 1),
    .domain = "usb",
    .num_entry = TU_ARRAY_SIZE(entries),
    .entries = entries,
};

static void usb_network_flush_tx(void) {
    if (tud_ready() && tx_pbuf_head != tx_pbuf_tail && tud_network_can_xmit(tx_pbuf_queue[tx_pbuf_tail]->tot_len)) {
        struct pbuf *p = tx_pbuf_queue[tx_pbuf_tail];
        tx_pbuf_tail = (tx_pbuf_tail + 1) % TX_PBUF_QUEUE_LEN;
        tud_network_xmit(p, 0);
    }
}

static err_t linkoutput_fn(struct netif *netif, struct pbuf *p) {
    (void)netif;
    if (!tud_ready()) return ERR_USE;

    unsigned int next_head = (tx_pbuf_head + 1) % TX_PBUF_QUEUE_LEN;
    if (next_head == tx_pbuf_tail) return ERR_USE;

    pbuf_ref(p);
    tx_pbuf_queue[tx_pbuf_head] = p;
    tx_pbuf_head = next_head;
    return ERR_OK;
}

static err_t netif_init_cb(struct netif *netif) {
    netif->mtu = CFG_TUD_NET_MTU - SIZEOF_ETH_HDR;
    netif->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_LINK_UP | NETIF_FLAG_UP;
    netif->name[0] = 'E';
    netif->name[1] = 'X';
    netif->linkoutput = linkoutput_fn;
    netif->output = etharp_output;
    return ERR_OK;
}

static bool dns_query_proc(const char *name, ip4_addr_t *addr) {
    if (strcmp(name, "beacon.atx") == 0 || strcmp(name, "www.beacon.atx") == 0 ||
        strncmp(name, "wpad", 4) == 0) {
        *addr = ipaddr;
        return true;
    }
    return false;
}

void tud_network_init_cb(void) {
    while (tx_pbuf_tail != tx_pbuf_head) {
        pbuf_free(tx_pbuf_queue[tx_pbuf_tail]);
        tx_pbuf_tail = (tx_pbuf_tail + 1) % TX_PBUF_QUEUE_LEN;
    }
    tx_pbuf_head = tx_pbuf_tail = 0;
}

void tud_mount_cb(void) {
    tud_network_init_cb();
}

void tud_umount_cb(void) {
    tud_network_init_cb();
}

void tud_suspend_cb(bool remote_wakeup_en) {
    (void)remote_wakeup_en;
    tud_network_init_cb();
}

bool tud_network_recv_cb(const uint8_t *src, uint16_t size) {
    if (size) {
        struct pbuf *p = pbuf_alloc(PBUF_RAW, size, PBUF_POOL);
        if (p != NULL) {
            if (pbuf_take(p, src, size) != ERR_OK || netif_data.input(p, &netif_data) != ERR_OK) {
                pbuf_free(p);
            }
        }
        tud_network_recv_renew();
    }
    return true;
}

uint16_t tud_network_xmit_cb(uint8_t *dst, void *ref, uint16_t arg) {
    struct pbuf *p = (struct pbuf *)ref;
    (void)arg;
    uint16_t len = pbuf_copy_partial(p, dst, p->tot_len, 0);
    pbuf_free(p);
    return len;
}

int main(void) {
    app_init(to_ms_since_boot(get_absolute_time()));

    tusb_rhport_init_t dev_init = { .role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_AUTO };
    if (!tusb_init(BOARD_TUD_RHPORT, &dev_init)) panic("USB initialization failed");

    lwip_init();
    netif_data.hwaddr_len = sizeof(tud_network_mac_address);
    memcpy(netif_data.hwaddr, tud_network_mac_address, sizeof(tud_network_mac_address));
    netif_data.hwaddr[5] ^= 0x01;
    if (netif_add(&netif_data, &ipaddr, &netmask, &gateway, NULL, netif_init_cb, ethernet_input) == NULL) {
        panic("Network interface initialization failed");
    }
    netif_set_default(&netif_data);
    netif_set_link_up(&netif_data);

    if (dhserv_init(&dhcp_config) != ERR_OK) panic("DHCP initialization failed");
    if (dnserv_init(IP_ADDR_ANY, 53, dns_query_proc) != ERR_OK) panic("DNS initialization failed");
    httpd_init();

    while (true) {
        tud_task();
        sys_check_timeouts();
        usb_network_flush_tx();
        app_tick(to_ms_since_boot(get_absolute_time()));
    }
}

sys_prot_t sys_arch_protect(void) { return 0; }
void sys_arch_unprotect(sys_prot_t pval) { (void)pval; }
uint32_t sys_now(void) { return to_ms_since_boot(get_absolute_time()); }
