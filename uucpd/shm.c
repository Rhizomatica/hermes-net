/* Rhizo-uuardop: Tools to integrate Ardop to UUCP
 * Copyright (C) 2019 Rhizomatica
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
 * Routines to call uucico when receiving a call
 */

/**
 * @file shm.c
 * @author Rafael Diniz
 * @date 14 Aug 2019
 * @brief Shared memory routines
 *
 * Shared memory routines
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
#include <poll.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <dirent.h>
#include <sys/inotify.h>
#include <libgen.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <grp.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/mman.h>

#include "shm.h"

/* Local to each executable. Set once before its worker threads start. */
static int bridge_semid = -1;

bool bridge_startup(key_t key)
{
    /* Slot 0 protects bridges/rings; slot 1 belongs to the daemon for its
     * lifetime. Never remove/reinitialize an existing set: SEM_UNDO claims
     * may belong to a surviving uuport or another live daemon. */
    int semid = semget(key, 2, 0666 | IPC_CREAT | IPC_EXCL);
    if (semid >= 0) {
        unsigned short values[2] = {1, 1};
        union { int val; struct semid_ds *buf; unsigned short *array; } arg;
        arg.array = values;
        if (semctl(semid, 0, SETALL, arg) < 0)
            return false;
    } else if (errno == EEXIST) {
        semid = semget(key, 2, 0);
    }
    if (semid < 0)
        return false;
    struct sembuf claim[2] = {
        {0, -1, SEM_UNDO | IPC_NOWAIT},
        {1, -1, SEM_UNDO | IPC_NOWAIT}
    };
    if (semop(semid, claim, 2) < 0)
        return false;
    bridge_semid = semid;
    return true;
}

bool bridge_open(key_t key)
{
    /* Only the daemon creates or initializes the set. */
    bridge_semid = semget(key, 2, 0);
    if (bridge_semid < 0)
        return false;
    /* The set persists across exits. Do not wait on a stale connector. */
    int available = semctl(bridge_semid, 1, GETVAL);
    if (available > 0)
        errno = ENOTCONN;
    return available == 0;
}

bool bridge_claim(void)
{
    /* Require a live daemon (slot 1 held) in the same operation as taking
     * the bridge. SEM_UNDO restores slot 1 if the daemon dies. */
    struct sembuf claim[] = {
        {1, 0, IPC_NOWAIT},
        {0, -1, SEM_UNDO | IPC_NOWAIT}
    };
    return semop(bridge_semid, claim, 2) == 0;
}

void bridge_release(void)
{
    struct sembuf op = {0, 1, SEM_UNDO | IPC_NOWAIT};
    if (semop(bridge_semid, &op, 1) < 0)
        perror("bridge_release");
}

bool shm_is_created(key_t key, size_t size)
{
    int shmid = shmget(key, size, 0);

    if (shmid == -1)
    {
        return false;
    }

    return true;
}

// check of key is already not created before calling this!
bool shm_create(key_t key, size_t size)
{
    int shmid = shmget(key, size, 0666 | IPC_CREAT | IPC_EXCL);

    if (shmid == -1)
    {
        return false;
    }

    return true;
}

bool shm_destroy(key_t key, size_t size)
{
    int shmid = shmget(key, size, 0);

    if (shmid == -1)
    {
        return false;
    }

    shmctl(shmid,IPC_RMID,NULL);

    return true;
}

void *shm_attach(key_t key, size_t size)
{
    int shmid = shmget(key, size, 0);

    if (shmid == -1)
    {
        return NULL;
    }

    void *ptr = shmat(shmid, NULL, 0);
    if (ptr == (void *) -1)
    {
        return NULL;
    }

    return ptr;
}

bool shm_dettach(key_t key, size_t size, void *ptr)
{
    int shmid = shmget(key, size, 0);

    if (shmid == -1)
    {
        return false;
    }

    shmdt(ptr);

    return true;
}
