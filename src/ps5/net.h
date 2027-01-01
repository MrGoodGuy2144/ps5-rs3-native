// SPDX-License-Identifier: GPL-3.0-or-later
/* Sockets: what other areas may use, and what the console offers to net*.c. */
#pragma once
#include <stdint.h>

/* FILES: fcntl() on sockets can be refused for apps; use these there.
 * is_socket keeps errno. The others return 0 or 1, or -1 with the console's errno. */
int is_socket(int fd);
int net_get_nonblock(int fd);
int net_set_nonblock(int fd, int on);

/* ---- net_host.c; tests/ps5/pc/fake_net.c on the PC. IPv4 addresses in network order. ---- */
struct dns_server { uint32_t ip; uint16_t port; };
int host_dns_servers(struct dns_server* out, int max);
int host_own_address(uint32_t* ip, uint32_t* mask); /* 0 = no network */
/* The system's own lookup: number of addresses, or a Linux EAI_ number. */
int host_lookup(const char* name, uint32_t* out, int max);

/* ---- net_dns.c ---- */
#define DNS_MAX 8
int dns_question(uint8_t* packet, int room, uint16_t id, const char* name); /* length, 0 = not a possible name */
/* Number of addresses, or a Linux EAI_ number; 0 = this is not the answer to that question. */
int dns_answer(const uint8_t* packet, int n, const uint8_t* question, int question_n, uint32_t* out, int max, uint32_t* ttl);
int dns_lookup(const char* name, uint32_t* out, int max, uint32_t* ttl);

/* net_log.c: a debug log of connections */
void net_log_connect(int fd, const void* address, uint32_t n, int result);
void net_log_data(int fd, int sending, int64_t n, int error);
void net_log_look(int fd);
void net_log_close(int fd);
void net_log_all(void);
