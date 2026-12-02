#include <lwip/opt.h>
#include <lwip/tcpip.h>

#if !LWIP_TCPIP_CORE_LOCKING
#error "The DNS cache workaround requires lwIP TCP/IP core locking."
#endif

extern "C" void __real_dns_clear_cache();

extern "C" void __wrap_dns_clear_cache() {
    const bool alreadyLocked = sys_thread_tcpip(LWIP_CORE_LOCK_QUERY_HOLDER);
    if (!alreadyLocked) LOCK_TCPIP_CORE();
    __real_dns_clear_cache();
    if (!alreadyLocked) UNLOCK_TCPIP_CORE();
}
