/*
Copyright (c) 2009-2021 Roger Light <roger@atchoo.org>

All rights reserved. This program and the accompanying materials
are made available under the terms of the Eclipse Public License 2.0
and Eclipse Distribution License v1.0 which accompany this distribution.

The Eclipse Public License is available at
   https://www.eclipse.org/legal/epl-2.0/
and the Eclipse Distribution License is available at
  http://www.eclipse.org/org/documents/edl-v10.php.

SPDX-License-Identifier: EPL-2.0 OR BSD-3-Clause

Contributors:
   Roger Light - initial implementation and documentation.
*/

#include "config.h"

#include <assert.h>
#include <errno.h>
#include <string.h>

#ifdef WITH_BROKER
#  include "mosquitto_broker_internal.h"
#  if defined(WITH_WEBSOCKETS) && WITH_WEBSOCKETS == WS_IS_LWS
#    include <libwebsockets.h>
#  endif
#else
#  include "read_handle.h"
#endif

#include "callbacks.h"
#include "mosquitto/mqtt_protocol.h"
#include "net_mosq.h"
#include "packet_mosq.h"
#include "read_handle.h"
#include "util_mosq.h"
#ifdef WITH_BROKER
#  include "sys_tree.h"
#  include "send_mosq.h"
#else
#  define metrics__int_inc(stat, val)
#  define metrics__int_dec(stat, val)
#endif


int packet__alloc(struct mosquitto__packet **packet, uint8_t command, uint32_t remaining_length)
{
	uint8_t remaining_bytes[5] = {0}, byte;
	int8_t remaining_count;
	uint32_t packet_length;
	uint32_t remaining_length_stored;
	int i;

	assert(packet);

	remaining_length_stored = remaining_length;
	remaining_count = 0;
	do{
		byte = remaining_length % 128;
		remaining_length = remaining_length / 128;
		/* If there are more digits to encode, set the top bit of this digit */
		if(remaining_length > 0){
			byte = byte | 0x80;
		}
		remaining_bytes[remaining_count] = byte;
		remaining_count++;
	}while(remaining_length > 0 && remaining_count < 5);
	if(remaining_count == 5){
		return MOSQ_ERR_PAYLOAD_SIZE;
	}

	packet_length = remaining_length_stored + 1 + (uint8_t)remaining_count;
	(*packet) = mosquitto_malloc(sizeof(struct mosquitto__packet) + packet_length + WS_PACKET_OFFSET);
	if((*packet) == NULL){
		return MOSQ_ERR_NOMEM;
	}

	/* Clear memory for everything but the payload - that will be set to valid
	 * values when the actual payload is copied in. */
	memset((*packet), 0, sizeof(struct mosquitto__packet));
	(*packet)->command = command;
	(*packet)->remaining_length = remaining_length_stored;
	(*packet)->remaining_count = remaining_count;
	(*packet)->packet_length = packet_length + WS_PACKET_OFFSET;

	(*packet)->payload[WS_PACKET_OFFSET] = (*packet)->command;
	for(i=0; i<(*packet)->remaining_count; i++){
		(*packet)->payload[WS_PACKET_OFFSET+i+1] = remaining_bytes[i];
	}
	(*packet)->pos = WS_PACKET_OFFSET + 1U + (uint8_t)(*packet)->remaining_count;

	return MOSQ_ERR_SUCCESS;
}


/* Reset the per-packet fields after a packet has been handled, without
 * touching the buffered byte stream or the parse cursor. The cursor keeps
 * advancing through packets already in the buffer, so draining a large read
 * full of small packets costs no memmove calls at all. */
static void packet__reset_current(struct mosquitto__packet_in *packet)
{
	/* payload normally points inside packet_buffer and must not be freed; a
	 * separately allocated payload (e.g. SOCKS, libwebsockets) is owned here. */
	if(packet->payload && !packet->payload_in_buffer){
		mosquitto_FREE(packet->payload);
	}else{
		packet->payload = NULL;
	}
	packet->payload_in_buffer = false;
	packet->command = 0;
	packet->remaining_count = 0;
	packet->remaining_mult = 1;
	packet->remaining_length = 0;
	packet->to_process = 0;
	packet->pos = 0;
}


void packet__cleanup(struct mosquitto__packet_in *packet)
{
	if(!packet){
		return;
	}

	packet__reset_current(packet);
	/* Full reset: discard any buffered bytes as well. Used when a connection
	 * is torn down or re-established, where partially received data belongs
	 * to the old socket and cannot be continued. */
	packet->parse_offset = 0;
	packet->packet_buffer_to_process = 0;
}


void packet__cleanup_all_no_locks(struct mosquitto *mosq)
{
	struct mosquitto__packet *packet;

	/* Out packet cleanup */
	while(mosq->out_packet){
		packet = mosq->out_packet;
		/* Free data and reset values */
		mosq->out_packet = mosq->out_packet->next;

		mosquitto_FREE(packet);
	}
	metrics__int_dec(mosq_gauge_out_packets, mosq->out_packet_count);
	metrics__int_dec(mosq_gauge_out_packet_bytes, mosq->out_packet_bytes);
	mosq->out_packet_count = 0;
	mosq->out_packet_bytes = 0;
	mosq->out_packet_last = NULL;

	packet__cleanup(&mosq->in_packet);
}


void packet__cleanup_all(struct mosquitto *mosq)
{
	COMPAT_pthread_mutex_lock(&mosq->out_packet_mutex);
	packet__cleanup_all_no_locks(mosq);
	COMPAT_pthread_mutex_unlock(&mosq->out_packet_mutex);
}


static void packet__queue_append(struct mosquitto *mosq, struct mosquitto__packet *packet)
{
#ifdef WITH_BROKER
	if(db.config->max_queued_messages > 0 && mosq->out_packet_count >= db.config->max_queued_messages){
		mosquitto_free(packet);
		if(mosq->is_dropping == false){
			mosq->is_dropping = true;
			log__printf(NULL, MOSQ_LOG_NOTICE,
					"Outgoing messages are being dropped for client %s.",
					mosq->id);
		}
		metrics__int_inc(mosq_counter_mqtt_publish_dropped, 1);
		return;
	}
#endif

	COMPAT_pthread_mutex_lock(&mosq->out_packet_mutex);
	if(mosq->out_packet){
		mosq->out_packet_last->next = packet;
	}else{
		mosq->out_packet = packet;
	}
	mosq->out_packet_last = packet;
	mosq->out_packet_count++;
	mosq->out_packet_bytes += packet->packet_length;
	metrics__int_inc(mosq_gauge_out_packets, 1);
	metrics__int_inc(mosq_gauge_out_packet_bytes, packet->packet_length);
	COMPAT_pthread_mutex_unlock(&mosq->out_packet_mutex);
}


int packet__queue(struct mosquitto *mosq, struct mosquitto__packet *packet)
{
#ifndef WITH_BROKER
	char sockpair_data = 0;
#endif
	assert(mosq);
	assert(packet);

#if defined(WITH_BROKER) && defined(WITH_WEBSOCKETS) && WITH_WEBSOCKETS == WS_IS_LWS
	if(mosq->wsi){
		packet->next = NULL;
		packet->pos = WS_PACKET_OFFSET;
		packet->to_process = packet->packet_length - WS_PACKET_OFFSET;

		packet__queue_append(mosq, packet);

		lws_callback_on_writable(mosq->wsi);
		return MOSQ_ERR_SUCCESS;
	}else
#elif defined(WITH_WEBSOCKETS) && WITH_WEBSOCKETS == WS_IS_BUILTIN
	if(mosq->transport == mosq_t_ws){
		ws__prepare_packet(mosq, packet);
	}else
#endif
	{
		/* Normal TCP */
		packet->next = NULL;
		packet->pos = WS_PACKET_OFFSET;
		packet->to_process = packet->packet_length - WS_PACKET_OFFSET;
	}

	packet__queue_append(mosq, packet);

#ifdef WITH_BROKER
	return packet__write(mosq);
#else
	/* Write a single byte to sockpairW (connected to sockpairR) to break out
	 * of select() if in threaded mode. */
	if(mosq->sockpairW != INVALID_SOCKET){
#  ifndef WIN32
		if(write(mosq->sockpairW, &sockpair_data, 1)){
		}
#  else
		send(mosq->sockpairW, &sockpair_data, 1, 0);
#  endif
	}

	if(mosq->callback_depth == 0 && mosq->threaded == mosq_ts_none){
		return packet__write(mosq);
	}else{
		return MOSQ_ERR_SUCCESS;
	}
#endif
}


int packet__check_oversize(struct mosquitto *mosq, uint32_t remaining_length)
{
	uint32_t len;

	if(mosq->maximum_packet_size == 0){
		return MOSQ_ERR_SUCCESS;
	}

	len = 1 + remaining_length + mosquitto_varint_bytes(remaining_length);
	if(len > mosq->maximum_packet_size){
		return MOSQ_ERR_OVERSIZE_PACKET;
	}else{
		return MOSQ_ERR_SUCCESS;
	}
}

struct mosquitto__packet *packet__get_next_out(struct mosquitto *mosq)
{
	struct mosquitto__packet *packet = NULL;

	COMPAT_pthread_mutex_lock(&mosq->out_packet_mutex);
	if(mosq->out_packet){
		mosq->out_packet_count--;
		mosq->out_packet_bytes -= mosq->out_packet->packet_length;
		metrics__int_dec(mosq_gauge_out_packets, 1);
		metrics__int_dec(mosq_gauge_out_packet_bytes, mosq->out_packet->packet_length);

		mosq->out_packet = mosq->out_packet->next;
		if(!mosq->out_packet){
			mosq->out_packet_last = NULL;
		}
		packet = mosq->out_packet;
	}
	COMPAT_pthread_mutex_unlock(&mosq->out_packet_mutex);

	return packet;
}


int packet__write(struct mosquitto *mosq)
{
	ssize_t write_length;
	struct mosquitto__packet *packet, *next_packet;
	enum mosquitto_client_state state;

	if(!mosq){
		return MOSQ_ERR_INVAL;
	}
	if(!net__is_connected(mosq)){
		return MOSQ_ERR_NO_CONN;
	}

	COMPAT_pthread_mutex_lock(&mosq->out_packet_mutex);
	packet = mosq->out_packet;
	COMPAT_pthread_mutex_unlock(&mosq->out_packet_mutex);

	if(packet == NULL){
		return MOSQ_ERR_SUCCESS;
	}

#ifdef WITH_BROKER
	mux__add_out(mosq);
#endif

	state = mosquitto__get_state(mosq);
	if(state == mosq_cs_connect_pending){
		return MOSQ_ERR_SUCCESS;
	}

	while(packet){
		while(packet->to_process > 0){
			write_length = net__write(mosq, &(packet->payload[packet->pos]), packet->to_process);
			if(write_length > 0){
				metrics__int_inc(mosq_counter_bytes_sent, write_length);
				packet->to_process -= (uint32_t)write_length;
				packet->pos += (uint32_t)write_length;
			}else{
				WINDOWS_SET_ERRNO_RW();
				if(errno == EAGAIN || errno == COMPAT_EWOULDBLOCK
#ifdef WIN32
						|| errno == WSAENOTCONN
#endif
						){
					return MOSQ_ERR_SUCCESS;
				}else{
					switch(errno){
						case COMPAT_ECONNRESET:
							return MOSQ_ERR_CONN_LOST;
						case COMPAT_EINTR:
							return MOSQ_ERR_SUCCESS;
						case EPROTO:
							return MOSQ_ERR_TLS;
						default:
							return MOSQ_ERR_ERRNO;
					}
				}
			}
		}

		metrics__int_inc(mosq_counter_messages_sent, 1);
		if(((packet->command)&0xF6) == CMD_PUBLISH){
#ifndef WITH_BROKER
			callback__on_publish(mosq, packet->mid, 0, NULL);
		}else if(((packet->command)&0xF0) == CMD_DISCONNECT){
			net__socket_shutdown(mosq);
			return MOSQ_ERR_SUCCESS;
#endif
		}

		next_packet = packet__get_next_out(mosq);
		mosquitto_FREE(packet);
		packet = next_packet;

#ifdef WITH_BROKER
		mosq->next_msg_out = db.now_s + mosq->keepalive;
#else
		COMPAT_pthread_mutex_lock(&mosq->msgtime_mutex);
		mosq->next_msg_out = mosquitto_time() + mosq->keepalive;
		COMPAT_pthread_mutex_unlock(&mosq->msgtime_mutex);
#endif
	}
#ifdef WITH_BROKER
	if(mosq->out_packet == NULL){
		mux__remove_out(mosq);
	}
#endif
	return MOSQ_ERR_SUCCESS;
}


static int read_header(struct mosquitto *mosq, ssize_t (*func_read)(struct mosquitto *, void *, size_t))
{
	ssize_t read_length;
	uint8_t *buf;
	uint32_t got = 0;

	while(1){
		if(mosq->in_packet.packet_buffer_to_process == mosq->in_packet.packet_buffer_size){
			/* Reclaim the space of packets already handled before growing. */
			if(mosq->in_packet.parse_offset > 0){
				uint32_t remaining = mosq->in_packet.packet_buffer_to_process
						- mosq->in_packet.parse_offset;
				if(remaining > 0){
					memmove(mosq->in_packet.packet_buffer,
							&mosq->in_packet.packet_buffer[mosq->in_packet.parse_offset],
							remaining);
				}
				mosq->in_packet.packet_buffer_to_process = remaining;
				mosq->in_packet.parse_offset = 0;
			}
		}
		if(mosq->in_packet.packet_buffer_to_process == mosq->in_packet.packet_buffer_size){
			buf = mosquitto_realloc(mosq->in_packet.packet_buffer, (size_t)mosq->in_packet.packet_buffer_size*2);
			if(!buf){
				return MOSQ_ERR_NOMEM;
			}
			mosq->in_packet.packet_buffer = buf;
			mosq->in_packet.packet_buffer_size *= 2;
		}
		read_length = func_read(mosq, &mosq->in_packet.packet_buffer[mosq->in_packet.packet_buffer_to_process],
				mosq->in_packet.packet_buffer_size - mosq->in_packet.packet_buffer_to_process);
		if(read_length > 0){
			mosq->in_packet.packet_buffer_to_process += (uint32_t)read_length;
			got += (uint32_t)read_length;
#ifdef WITH_BROKER
			metrics__int_inc(mosq_counter_bytes_received, read_length);
#endif
			/* Any number of newly arrived bytes is enough: the parser below
			 * works incrementally and keeps whatever it cannot consume. */
			return MOSQ_ERR_SUCCESS;
		}else{
			if(read_length == 0){
				if(got){
					return MOSQ_ERR_SUCCESS;
				}
				return MOSQ_ERR_CONN_LOST; /* EOF */
			}
			WINDOWS_SET_ERRNO_RW();
			if(errno == EAGAIN || errno == COMPAT_EWOULDBLOCK){
				return MOSQ_ERR_SUCCESS;
			}else{
				switch(errno){
					case COMPAT_ECONNRESET:
						return MOSQ_ERR_CONN_LOST;
					case COMPAT_EINTR:
						return MOSQ_ERR_SUCCESS;
					default:
						return MOSQ_ERR_ERRNO;
				}
			}
		}
	}
}


/* Internal return codes: the packet is valid so far, but more socket data is
 * needed before it can be completed. Not protocol errors and never returned
 * outside this file. */
#define PACKET__HEADER_INCOMPLETE 1000
#define PACKET__NEED_MORE_DATA 1001

/* Decode a fixed header entirely contained in buf[0..avail-1]. Returns
 * MOSQ_ERR_SUCCESS only when the remaining length field is complete, i.e. a
 * terminating byte (high bit clear) was found within `avail`. A truncated
 * field that still has every continuation bit set is reported with
 * PACKET__HEADER_INCOMPLETE so callers wait for more data instead of
 * misparsing a partial length. */
static int packet__decode_fixed_header(const uint8_t *buf, uint32_t avail, uint32_t *remaining_length, uint8_t *header_length)
{
	uint32_t value = 0;
	uint32_t mult = 1;
	uint8_t byte;
	uint8_t i = 1;

	do{
		/* Max 4 bytes length for remaining length as defined by protocol.
		 * Anything more likely means a broken/malicious client.
		 */
		if(i > 4){
			return MOSQ_ERR_MALFORMED_PACKET;
		}
		if(i >= avail){
			/* Header split across reads and not yet complete: wait for more. */
			return PACKET__HEADER_INCOMPLETE;
		}
		byte = buf[i];
		value += (byte & 127) * mult;
		mult *= 128;
		i++;
	}while((byte & 128) != 0);

	*remaining_length = value;
	*header_length = i;
	return MOSQ_ERR_SUCCESS;
}


#ifdef WITH_BROKER


static int packet__check_in_packet_oversize(struct mosquitto *mosq)
{
	uint32_t packet_length = 1 + mosquitto_varint_bytes(mosq->in_packet.remaining_length) + mosq->in_packet.remaining_length;

	switch(mosq->in_packet.command & 0xF0){
		case CMD_CONNECT:
			if(packet_length > db.config->packet_max_connect){
				return MOSQ_ERR_OVERSIZE_PACKET;
			}
			break;

		case CMD_PUBACK:
		case CMD_PUBREC:
		case CMD_PUBREL:
		case CMD_PUBCOMP:
		case CMD_UNSUBACK:
			if(mosq->protocol == mosq_p_mqtt5){
				if(packet_length > db.config->packet_max_simple){
					return MOSQ_ERR_OVERSIZE_PACKET;
				}
			}else{
				if(mosq->in_packet.remaining_length != 2){
					return MOSQ_ERR_MALFORMED_PACKET;
				}
			}
			break;

		case CMD_PINGREQ:
		case CMD_PINGRESP:
			if(mosq->in_packet.remaining_length != 0){
				return MOSQ_ERR_MALFORMED_PACKET;
			}
			break;

		case CMD_DISCONNECT:
			if(mosq->protocol == mosq_p_mqtt5){
				if(packet_length > db.config->packet_max_simple){
					return MOSQ_ERR_OVERSIZE_PACKET;
				}
			}else{
				if(mosq->in_packet.remaining_length != 0){
					return MOSQ_ERR_MALFORMED_PACKET;
				}
			}
			break;

		case CMD_SUBSCRIBE:
		case CMD_UNSUBSCRIBE:
			if(mosq->protocol == mosq_p_mqtt5 && packet_length > db.config->packet_max_sub){
				return MOSQ_ERR_OVERSIZE_PACKET;
			}
			break;

		case CMD_AUTH:
			if(packet_length > db.config->packet_max_auth){
				return MOSQ_ERR_OVERSIZE_PACKET;
			}
			break;

	}

	if(db.config->max_packet_size > 0 && packet_length > db.config->max_packet_size){
		if(mosq->protocol == mosq_p_mqtt5){
			send__disconnect(mosq, MQTT_RC_PACKET_TOO_LARGE, NULL);
		}
		return MOSQ_ERR_OVERSIZE_PACKET;
	}

	return MOSQ_ERR_SUCCESS;
}
#endif


/* Parse complete packets out of the buffered input stream.
 *
 * The buffer holds bytes from one socket; parse_offset marks the start of the
 * packet currently being assembled, packet_buffer_to_process the end of valid
 * data. A packet whose fixed header or body is incomplete stays in the buffer
 * and is resumed on the next read without any state being lost, so any
 * segmentation of the byte stream yields the same sequence of packets.
 * Handled packets only advance the cursor; their space is reclaimed by a
 * single memmove in read_header() when a future read needs room, leaving
 * small-packet streams free of per-packet copies. */
static int packet__read_single(struct mosquitto *mosq, enum mosquitto_client_state state)
{
	uint8_t *buf = mosq->in_packet.packet_buffer + mosq->in_packet.parse_offset;
	uint32_t avail = mosq->in_packet.packet_buffer_to_process - mosq->in_packet.parse_offset;
	uint32_t packet_length;
	uint8_t header_length;
	int rc = 0;

	if(avail < 2){
		/* Need at least a command byte and the start of a remaining length. */
		return PACKET__NEED_MORE_DATA;
	}

	mosq->in_packet.command = buf[0];
#ifdef WITH_BROKER
	/* Clients must send CONNECT as their first command. */
	if(!(mosq->bridge) && state == mosq_cs_new && (mosq->in_packet.command&0xF0) != CMD_CONNECT){
		log__printf(NULL, MOSQ_LOG_INFO, "Protocol error from %s:%d: First packet not CONNECT (%02X).",
				mosq->address, mosq->remote_port, mosq->in_packet.command);
		return MOSQ_ERR_PROTOCOL;
	}else if((mosq->in_packet.command&0xF0) == CMD_RESERVED){
		if(mosq->protocol == mosq_p_mqtt5){
			send__disconnect(mosq, MQTT_RC_PROTOCOL_ERROR, NULL);
		}
		log__printf(NULL, MOSQ_LOG_INFO, "Protocol error from %s:%d: RESERVED packet.",
				mosq->address, mosq->remote_port);
		return MOSQ_ERR_PROTOCOL;
	}
#else
	UNUSED(state);
#endif

	rc = packet__decode_fixed_header(buf, avail, &mosq->in_packet.remaining_length, &header_length);
	if(rc == PACKET__HEADER_INCOMPLETE){
		/* Remaining length field spans reads; keep everything and retry once
		 * more data has arrived. */
		return PACKET__NEED_MORE_DATA;
	}else if(rc){
		return rc;
	}
	/* remaining_count is the number of bytes that the remaining_length
	 * parameter occupied in this incoming packet. */
	mosq->in_packet.remaining_count = (int8_t)(header_length - 1);

#ifdef WITH_BROKER
	rc = packet__check_in_packet_oversize(mosq);
	if(rc){
		return rc;
	}
#else
	/* FIXME - client case for incoming message received from broker too large */
#endif

	packet_length = header_length + mosq->in_packet.remaining_length;
	if(avail < packet_length){
		/* The rest of this packet hasn't arrived yet. It stays at the front of
		 * the buffer and parsing resumes at the same command byte when more
		 * data has been read. */
		if(packet_length - avail > 1000){
			/* Update last_msg_in time if more than 1000 bytes left to
			 * receive. Helps when receiving large messages.
			 * This is an arbitrary limit, but with some consideration.
			 * If a client can't send 1000 bytes in a second it
			 * probably shouldn't be using a 1 second keep alive. */
#ifdef WITH_BROKER
			keepalive__update(mosq);
#else
			COMPAT_pthread_mutex_lock(&mosq->msgtime_mutex);
			mosq->last_msg_in = mosquitto_time();
			COMPAT_pthread_mutex_unlock(&mosq->msgtime_mutex);
#endif
		}
		mosq->in_packet.command = 0;
		mosq->in_packet.remaining_count = 0;
		mosq->in_packet.remaining_length = 0;
		return PACKET__NEED_MORE_DATA;
	}

	/* Hand the body straight out of the input buffer. It remains valid for the
	 * whole of handle__packet(); it is not moved or freed in between. */
	if(mosq->in_packet.remaining_length > 0){
		mosq->in_packet.payload = &buf[header_length];
		mosq->in_packet.payload_in_buffer = true;
	}else{
		mosq->in_packet.payload = NULL;
	}
	mosq->in_packet.to_process = 0;

	/* Advance the parse cursor past this packet without moving any bytes.
	 * Reclaimed space is only compacted in read_header() when a future read
	 * needs room, so draining a large batch costs no per-packet memmove. */
	mosq->in_packet.parse_offset += packet_length;

	/* All data for this packet is read. */
	mosq->in_packet.pos = 0;
#ifdef WITH_BROKER
	metrics__int_inc(mosq_counter_messages_received, 1);
#endif
	rc = handle__packet(mosq);

	/* Reset per-packet fields but keep the buffered byte stream and parse
	 * cursor intact so subsequent packets already in the buffer are next. */
	packet__reset_current(&mosq->in_packet);

#ifdef WITH_BROKER
	keepalive__update(mosq);
#else
	COMPAT_pthread_mutex_lock(&mosq->msgtime_mutex);
	mosq->last_msg_in = mosquitto_time();
	COMPAT_pthread_mutex_unlock(&mosq->msgtime_mutex);
#endif
	return rc;
}


int packet__read(struct mosquitto *mosq)
{
	int rc = 0;
	enum mosquitto_client_state state;
	ssize_t (*local__read)(struct mosquitto *, void *, size_t);

	if(!mosq){
		return MOSQ_ERR_INVAL;
	}
	if(!net__is_connected(mosq)){
		return MOSQ_ERR_NO_CONN;
	}

#if defined(WITH_WEBSOCKETS) && WITH_WEBSOCKETS == WS_IS_BUILTIN
	if(mosq->transport == mosq_t_ws){
		local__read = net__read_ws;
	}else
#endif
	{
		local__read = net__read;
	}

	state = mosquitto__get_state(mosq);
	if(state == mosq_cs_connect_pending){
		return MOSQ_ERR_SUCCESS;
	}
	rc = read_header(mosq, local__read);
	if(rc){
		return rc;
	}
	/* Drain every complete packet currently in the buffer. A packet that is
	 * only partially received leaves its bytes in place and ends the loop; the
	 * next socket read appends the missing bytes after them. */
	while(1){
		rc = packet__read_single(mosq, state);
		if(rc == PACKET__NEED_MORE_DATA){
			/* Waiting on the socket; the partial packet is retained. */
			return MOSQ_ERR_SUCCESS;
		}else if(rc){
			return rc;
		}
		state = mosquitto__get_state(mosq);
		if(state == mosq_cs_connect_pending){
			return MOSQ_ERR_SUCCESS;
		}
		if(mosq->in_packet.parse_offset == mosq->in_packet.packet_buffer_to_process){
			break;
		}
	}

	return MOSQ_ERR_SUCCESS;
}
