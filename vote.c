/**
 * @file vote.c
 * @brief Voting terminal. Sends a vote or a query to the ballot box server
 *        and prints the server's reply.
 *
 * Course: CPE 2600
 * Section: 1XX
 * Assignment: Lab 15 - Final Project
 * @author Mac Patterson
 * Date: 12/09/2026
 *
 * Usage: ./vote -c candidate [-u voter_name]
 *        ./vote -l          (list candidates)
 *        ./vote -r          (show current results)
 */

#include <errno.h>
#include <fcntl.h>
#include <mqueue.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "vote_common.h"

#define TIMEOUT_SEC 3

static void usage(const char *prog);

int main(int argc, char *argv[])
{
    vote_msg_t msg = {0};
    int have_cmd = 0;
    int opt;

    msg.pid = getpid();
    struct passwd *pw = getpwuid(getuid());
    snprintf(msg.voter, NAME_LEN, "%s", pw != NULL ? pw->pw_name : "unknown");

    while ((opt = getopt(argc, argv, "c:u:lrh")) != -1)
    {
        switch (opt)
        {
            case 'c':
                msg.type = MSG_VOTE;
                snprintf(msg.candidate, NAME_LEN, "%s", optarg);
                have_cmd++;
                break;
            case 'u':
                snprintf(msg.voter, NAME_LEN, "%s", optarg);
                break;
            case 'l':
                msg.type = MSG_LIST;
                have_cmd++;
                break;
            case 'r':
                msg.type = MSG_RESULTS;
                have_cmd++;
                break;
            case 'h':
                usage(argv[0]);
                return 0;
            default:
                usage(argv[0]);
                return 1;
        }
    }

    if (have_cmd != 1)
    {
        usage(argv[0]);
        return 1;
    }

    /* Private reply queue so the server can answer just this terminal */
    char reply_name[64];
    snprintf(reply_name, sizeof(reply_name), "%s%d", REPLY_PREFIX, (int)msg.pid);

    struct mq_attr attr = {0};
    attr.mq_maxmsg = 1;
    attr.mq_msgsize = sizeof(reply_msg_t);

    mode_t old_mask = umask(0);
    mqd_t reply_mq = mq_open(reply_name, O_CREAT | O_RDONLY, 0666, &attr);
    umask(old_mask);
    if (reply_mq == (mqd_t)-1)
    {
        perror("mq_open reply");
        return 1;
    }

    mqd_t server_mq = mq_open(SERVER_QUEUE, O_WRONLY);
    if (server_mq == (mqd_t)-1)
    {
        fprintf(stderr, "Polls are closed (server is not running).\n");
        mq_close(reply_mq);
        mq_unlink(reply_name);
        return 1;
    }

    int status = 1;
    if (mq_send(server_mq, (const char *)&msg, sizeof(msg), 0) == -1)
    {
        perror("mq_send");
    }
    else
    {
        struct timespec deadline;
        clock_gettime(CLOCK_REALTIME, &deadline);
        deadline.tv_sec += TIMEOUT_SEC;

        reply_msg_t rep;
        if (mq_timedreceive(reply_mq, (char *)&rep, sizeof(rep), NULL, &deadline) == -1)
        {
            fprintf(stderr, "%s\n", errno == ETIMEDOUT ? "No reply from server." : strerror(errno));
        }
        else
        {
            printf("%s", rep.text);
            status = rep.ok ? 0 : 1;
        }
    }

    mq_close(server_mq);
    mq_close(reply_mq);
    mq_unlink(reply_name);
    return status;
}

/**
 * @brief Prints usage information.
 * @param prog program name
 */
static void usage(const char *prog)
{
    fprintf(stderr,
            "Usage:\n"
            "  %s -c candidate [-u voter_name]   cast a vote\n"
            "  %s -l                             list candidates\n"
            "  %s -r                             show current results\n",
            prog, prog, prog);
}
