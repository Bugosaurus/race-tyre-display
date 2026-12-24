// What the pages need from the device. net.c does it on the board, host/test.c plays the part on a PC.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#define MAX_NETS 16
typedef struct { char ssid[33]; int8_t bars; bool lock; } net_t;
typedef enum { JOIN_BUSY, JOIN_OK, JOIN_BAD, JOIN_FAILED } join_t;
void sys_scan(void);
int sys_nets(const net_t **list);              // -1 while searching
void sys_join(const char *ssid, const char *password);
join_t sys_join_state(void);
void sys_join_cancel(void);                    // back to the saved network
void sys_forget(void);
const char *sys_ssid(void);                    // the saved network, "" if there is none
bool sys_online(void);
void sys_ntp(void);                            // asks for the time again
typedef enum { NTP_NONE, NTP_BUSY, NTP_OK } ntp_t;
ntp_t sys_ntp_state(void);
bool sys_clock_ok(void);                       // false while the clock is only a guess
typedef enum { UPD_NONE, UPD_SEARCH, UPD_CURRENT, UPD_NEW, UPD_LOAD, UPD_READY, UPD_FAILED } upd_t;
upd_t sys_update(int *percent, const char **version);  // version: the new one, for example "0.4"
void sys_update_check(void);
void sys_update_install(void);                 // loads it and restarts
int64_t sys_data_at(void);                     // when the race data was last checked against the internet, UTC seconds, 0: never, still the built-in files
bool sys_data_busy(void);
void sys_data_check(void);
struct set;
void sys_save(const struct set *s);
void sys_restart(void);
void sys_reset(void);                          // forgets settings and network, then restarts
