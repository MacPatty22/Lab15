/**
 * @file vote_common.h
 * @brief Shared message formats and queue names for the voting machine.
 *
 * Course: CPE 2600
 * Section: 1XX
 * Assignment: Lab 15 - Final Project
 * @author Mac Patterson
 * Date: 12/09/2026
 */

#ifndef VOTE_COMMON_H
#define VOTE_COMMON_H

#include <sys/types.h>

#define SERVER_QUEUE "/vote_server"
#define REPLY_PREFIX "/vote_reply_"
#define NAME_LEN 32
#define REPLY_LEN 1024
#define MAX_MSGS 10

typedef enum
{
    MSG_VOTE,
    MSG_RESULTS,
    MSG_LIST
} msg_type_t;

/* Sent from a voting terminal to the server */
typedef struct
{
    msg_type_t type;
    pid_t pid;
    char voter[NAME_LEN];
    char candidate[NAME_LEN];
} vote_msg_t;

/* Sent from the server back to one terminal */
typedef struct
{
    int ok;
    char text[REPLY_LEN];
} reply_msg_t;

#endif
