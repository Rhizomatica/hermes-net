/* UUCPD: Tools which integrate HF to UUCP
 * Copyright (C) 2019-2015 Rhizomatica
 * Author: Rafael Diniz <rafael@riseup.net>
 *
 * This is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3, or (at your option)
 * any later version.
 *
 * This software is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this software; see the file COPYING.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street,
 * Boston, MA 02110-1301, USA.
 *
 */

/**
 * @file uuport.c
 * @author Rafael Diniz
 * @date 14 Aug 2019
 * @brief UUCP port
 *
 * UUPORT main C file.
 *
 */

#include <sys/ioctl.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <unistd.h>
#include <signal.h>
#include <time.h>
#include <poll.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>

#include "uucpd.h"
#include "uuport.h"
#include "shm.h"
#include "circular_buffer.h"

FILE *log_fd;
atomic_bool running_read;
atomic_bool running_write;
static atomic_bool stop_requested;

// How long uucico's line may wait for the link to come up.  Only a backstop:
// a connect the modem gives up on reaches uucpd as DISCONNECTED and ends this
// at once (clean_buffers).  40 s cut off Mercury's deep connect, which falls
// back to 13.5 s MFSK CALLs after two DATAC16 ones and on a weak link connects
// 50-100 s into the call, and more.  uucico waits as long for the Shere
// (CTIMEOUT, Rhizomatica/uucp 1.07-39): both run from the call's start.
#define TIMEOUT 180

void *read_thread(void *conn)
{
    rhizo_conn *connector = (rhizo_conn *) conn;
    uint8_t buffer[BUFFER_SIZE];
    int bytes_to_read = 0;
    int bytes_written = 0;
    int timeout_counter = TIMEOUT;

    while (running_read && !stop_requested && !connector->shutdown && !connector->clean_buffers)
    {
        if (connector->connected == false)
        {
            sleep(1);
            timeout_counter--;
            if (timeout_counter == 0)
            {
                running_read = false;
            }
        }
        else{
            timeout_counter = TIMEOUT;
        }

        bytes_to_read = circular_buf_size(connector->out_buffer_p);

        if (bytes_to_read == 0)
        { // we spinlock here
            usleep(100000); // 0.1s
            continue;
        }

        if (bytes_to_read > BUFFER_SIZE)
            bytes_to_read = BUFFER_SIZE;

        if (circular_buf_get_range(connector->out_buffer_p, buffer, bytes_to_read) != 0)
            continue;

        /* Nonblocking output lets retirement stop a backpressured bridge. */
        int offset = 0;
        while (offset < bytes_to_read && !stop_requested &&
               !connector->shutdown && !connector->clean_buffers) {
            bytes_written = write(1, buffer + offset, bytes_to_read - offset);
            if (bytes_written > 0) {
                offset += bytes_written;
            } else if (bytes_written < 0 &&
                       (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) {
                usleep(10000);
            } else {
                running_read = false;
                break;
            }
        }
        bytes_written = offset;

//        fprintf(log_fd, "uuport: %d bytes written to uucico\n", bytes_written);

    }
//    connector->session_counter_read++;

    return NULL;

}

void *write_thread(void *conn)
{
    rhizo_conn *connector = (rhizo_conn *) conn;
    uint8_t buffer[BUFFER_SIZE];
    int bytes_to_read = 0;
    int bytes_read = 0;

    while(running_write && !stop_requested && !connector->shutdown)
    {
        if (connector->clean_buffers == true)
        {
            running_write = false;
            continue;
        }
        // workaround to make protocol 'y' work better
        if (circular_buf_size(connector->in_buffer_p) > BUFFER_SIZE / 2)
        {
            usleep(100000); // 0.1s
            bytes_to_read = 1; // slow down...
        }
        else
        {
            bytes_to_read = 512; // protocol 'y' packet size
        }

        bytes_read = read(0, buffer, bytes_to_read);

        // fprintf(log_fd, "uuport: %d bytes read from uucico\n", bytes_read);

        if (bytes_read < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) {
            usleep(100000);
            continue;
        }
        if (bytes_read == -1)
        {
            fprintf(log_fd, "write_thread: Error in read(), errno: %d\n", errno);
            running_write = false;
            continue;
        }
        if (bytes_read == 0)
        {
            fprintf(log_fd, "write_thread: read() returned 0\n");
            running_write = false;
            continue;
        }

        while (running_write && !stop_requested && !connector->shutdown &&
               !connector->clean_buffers && circular_buf_free_size(connector->in_buffer_p) < bytes_read)
        {
            fprintf(log_fd, "Buffer full!\n");
            usleep(100000);
        }
        if (!running_write || stop_requested || connector->shutdown || connector->clean_buffers)
            break;
        circular_buf_put_range(connector->in_buffer_p, buffer, bytes_read);
    }

    running_read = false;
//    connector->session_counter_write++;

    return NULL;
}

void finish(int s){
    /* Never exit while either thread can own a shared ring's spinlock. */
    if (s != SIGPIPE)
        stop_requested = 1;
}


/* A reciprocal call can start while the modem is still tearing down the
 * last one. Never sleep holding the bridge or retain a mapping across a
 * daemon restart. A waiter must leave the previous session untouched. */
static rhizo_conn *wait_for_bridge(void)
{
    if (!bridge_open(SYSV_SEM_KEY_BRIDGE)) {
        perror("uuport: cannot open uucpd bridge");
        return NULL;
    }
    struct timespec deadline, now;
    if (clock_gettime(CLOCK_MONOTONIC, &deadline) < 0)
        return NULL;
    deadline.tv_sec += 60;
    while (!stop_requested) {
        if (clock_gettime(CLOCK_MONOTONIC, &now) < 0)
            return NULL;
        if (now.tv_sec > deadline.tv_sec ||
            (now.tv_sec == deadline.tv_sec && now.tv_nsec >= deadline.tv_nsec)) {
            fprintf(stderr, "uuport: link still busy after 60 seconds.\n");
            return NULL;
        }
        if (bridge_claim()) {
            rhizo_conn *conn = shm_attach(SYSV_SHM_KEY_STR, sizeof(*conn));
            if (!conn) {
                perror("uuport: cannot attach connector");
                bridge_release();
                return NULL;
            }
            bool stopped = conn->shutdown || stop_requested;
            if (!stopped && !conn->clean_buffers && !conn->uucico_active &&
                !conn->connected && !conn->waiting_for_connection)
                return conn;
            shmdt(conn);
            bridge_release();
            if (stopped)
                return NULL;
        } else if (errno != EAGAIN && errno != EINTR) {
            perror("uuport: cannot claim bridge");
            return NULL;
        }
        usleep(100000);
    }
    return NULL;
}

int main (int argc, char *argv[])
{
    rhizo_conn *connector = NULL;

    char log_file[BUFFER_SIZE];
    log_file[0] = 0;

    char remote_system[32];
    remote_system[0] = 0;

    signal (SIGINT, finish);
    signal (SIGTERM, finish);
    signal (SIGQUIT, finish);
    signal (SIGHUP, finish);
    signal (SIGPIPE, finish);

    if (argc < 1)
    {
    manual:
        fprintf(stderr, "Usage modes: \n%s -l logfile\n", argv[0]);
        fprintf(stderr, "%s -h\n", argv[0]);
        fprintf(stderr, "\nOptions:\n");
        fprintf(stderr, " -e logfile.txt               Log file (default is stderr).\n");
        fprintf(stderr, " -c system_name               Name of the remote system (default is don't change).\n");
        fprintf(stderr, " -h                           Prints this help.\n");
        exit(EXIT_FAILURE);
    }

    int opt;
    while ((opt = getopt(argc, argv, "hc:e:")) != -1)
    {
        switch (opt)
        {
        case 'h':
            goto manual;
            break;
        case 'e':
            strcpy(log_file, optarg);
            break;
        case 'c':
            strcpy(remote_system, optarg);
            break;
        default:
            goto manual;
        }
    }

    connector = wait_for_bridge();
    if (!connector)
        return EXIT_FAILURE;

    connector->in_buffer_p = circular_buf_connect_shm(INTERNAL_BUFFER_SIZE, SYSV_SHM_KEY_IB);
    connector->out_buffer_p = circular_buf_connect_shm(INTERNAL_BUFFER_SIZE, SYSV_SHM_KEY_OB);

    if (log_file[0])
    {
        log_fd = fopen(log_file, "a");
        if (log_fd == NULL)
        {
            fprintf(stderr, "Log file could not be opened: %s\n", log_file);
            fprintf(stderr, "Reverting to stderr log.\n");
            log_fd = stderr;
        }
    }
    else
    {
        log_fd = stderr;
    }

    if (remote_system[0])
    {
        strcpy(connector->remote_call_sign, remote_system);
    }

    pthread_t tid;
    int result = EXIT_FAILURE;
    int input_flags = fcntl(0, F_GETFL), output_flags = fcntl(1, F_GETFL);
    /* The writer may see EOF before read_thread even starts. */
    running_read = true;
    running_write = true;
    if (input_flags >= 0 && output_flags >= 0 &&
        fcntl(0, F_SETFL, input_flags | O_NONBLOCK) == 0 &&
        fcntl(1, F_SETFL, output_flags | O_NONBLOCK) == 0 &&
        pthread_create(&tid, NULL, write_thread, (void *) connector) == 0) {
        read_thread(connector);
        running_write = false;
        pthread_join(tid, NULL);
        result = EXIT_SUCCESS;
    }

    connector->clean_buffers = true;
    /* This acknowledgment is the last shared-state write of this bridge. */
    bridge_release();
    fclose(log_fd);
    return result;
}
