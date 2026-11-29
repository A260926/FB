#ifndef TASK_REPLAY_H
#define TASK_REPLAY_H
#include "cs104_connection.h"
#include "cs104_slave.h"
#include "hal_socket.h"
#include <stdint.h>
#include <stddef.h>
/* Deterministic memory HAL. Tests execute one driver at a time, never real peers. */
void replay_reset(uint64_t now);
void replay_time(uint64_t now);
uint64_t replay_now(void);
Socket replay_socket(void);
void replay_use(Socket socket);
void replay_feed(Socket socket, const uint8_t *bytes, size_t n, uint64_t at);
void replay_accept(Socket socket);
void replay_eof_at(Socket socket, uint64_t at);
unsigned replay_closed(Socket socket);
unsigned replay_reads(Socket socket);
unsigned replay_max_wait(void);
void replay_free(Socket socket);
/* Execute the actual production worker body synchronously, no scheduler races. */
void replay_master_worker(CS104_Connection connection);
#endif
