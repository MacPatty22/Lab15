/**
 * @file voteserver.c
 * @brief Ballot box server. Collects votes from any number of terminals
 *        over a POSIX message queue and writes the final results to a file.
 *
 * Course: CPE 2600
 * Section: 1XX
 * Assignment: Lab 15 - Final Project
 * @author Mac Patterson
 * Date: 12/09/2026
 *
 * Usage: ./voteserver [-c candidates_file] [-o results_file] [-h]
 */

#include <errno.h>
#include <fcntl.h>
#include <mqueue.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "vote_common.h"

typedef struct
{
    char name[NAME_LEN];
    int votes;
} candidate_t;

typedef struct
{
    candidate_t *cands;
    int num_cands;
    char (*voters)[NAME_LEN];
    int num_voters;
    int voter_cap;
} ballot_t;

static volatile sig_atomic_t running = 1;

static void handle_signal(int sig);
static int load_candidates(const char *path, ballot_t *b);
static void handle_vote(ballot_t *b, const vote_msg_t *msg, reply_msg_t *rep);
static void build_results(const ballot_t *b, char *buf, size_t len);
static void build_list(const ballot_t *b, char *buf, size_t len);
static void send_reply(pid_t pid, const reply_msg_t *rep);
static int write_results(const char *path, const ballot_t *b);
static void free_ballot(ballot_t *b);

int main(int argc, char *argv[])
{
    const char *cand_file = "candidates.txt";
    const char *out_file = "results.txt";
    int opt;

    while ((opt = getopt(argc, argv, "c:o:h")) != -1)
    {
        switch (opt)
        {
            case 'c':
                cand_file = optarg;
                break;
            case 'o':
                out_file = optarg;
                break;
            default:
                fprintf(stderr, "Usage: %s [-c candidates_file] [-o results_file]\n", argv[0]);
                return opt == 'h' ? 0 : 1;
        }
    }

    ballot_t ballot = {0};
    if (load_candidates(cand_file, &ballot) != 0)
    {
        free_ballot(&ballot);
        return 1;
    }

    struct sigaction sa = {0};
    sa.sa_handler = handle_signal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    struct mq_attr attr = {0};
    attr.mq_maxmsg = MAX_MSGS;
    attr.mq_msgsize = sizeof(vote_msg_t);

    /* Clear out a stale queue left from a crashed run */
    mq_unlink(SERVER_QUEUE);
    mode_t old_mask = umask(0);
    mqd_t mq = mq_open(SERVER_QUEUE, O_CREAT | O_RDONLY, 0666, &attr);
    umask(old_mask);
    if (mq == (mqd_t)-1)
    {
        perror("mq_open");
        free_ballot(&ballot);
        return 1;
    }

    printf("Polls are open with %d candidates. Press Ctrl+C to close.\n", ballot.num_cands);

    vote_msg_t msg;
    reply_msg_t rep;
    while (running)
    {
        if (mq_receive(mq, (char *)&msg, sizeof(msg), NULL) == -1)
        {
            if (errno == EINTR)
            {
                continue;
            }
            perror("mq_receive");
            break;
        }

        memset(&rep, 0, sizeof(rep));
        rep.ok = 1;
        if (msg.type == MSG_VOTE)
        {
            handle_vote(&ballot, &msg, &rep);
        }
        else if (msg.type == MSG_RESULTS)
        {
            build_results(&ballot, rep.text, sizeof(rep.text));
        }
        else
        {
            build_list(&ballot, rep.text, sizeof(rep.text));
        }
        send_reply(msg.pid, &rep);
    }

    printf("\nPolls closed.\n");
    mq_close(mq);
    mq_unlink(SERVER_QUEUE);

    char final[REPLY_LEN];
    build_results(&ballot, final, sizeof(final));
    printf("%s", final);
    if (write_results(out_file, &ballot) == 0)
    {
        printf("Results saved to %s\n", out_file);
    }

    free_ballot(&ballot);
    return 0;
}

/**
 * @brief Signal handler that tells the main loop to stop.
 * @param sig signal number (unused)
 */
static void handle_signal(int sig)
{
    (void)sig;
    running = 0;
}

/**
 * @brief Reads one candidate name per line into a dynamic array.
 * @param path candidates file path
 * @param b ballot to fill
 * @return 0 on success, -1 on error
 */
static int load_candidates(const char *path, ballot_t *b)
{
    FILE *fp = fopen(path, "r");
    if (fp == NULL)
    {
        perror(path);
        return -1;
    }

    char *line = NULL;
    size_t cap = 0;
    while (getline(&line, &cap, fp) != -1)
    {
        line[strcspn(line, "\r\n")] = '\0';
        if (line[0] == '\0')
        {
            continue;
        }

        candidate_t *tmp = realloc(b->cands, (b->num_cands + 1) * sizeof(candidate_t));
        if (tmp == NULL)
        {
            perror("realloc");
            free(line);
            fclose(fp);
            return -1;
        }
        b->cands = tmp;
        snprintf(b->cands[b->num_cands].name, NAME_LEN, "%s", line);
        b->cands[b->num_cands].votes = 0;
        b->num_cands++;
    }

    free(line);
    fclose(fp);

    if (b->num_cands == 0)
    {
        fprintf(stderr, "No candidates found in %s\n", path);
        return -1;
    }
    return 0;
}

/**
 * @brief Validates and records one vote. Each voter name can vote once.
 * @param b ballot state
 * @param msg incoming vote
 * @param rep reply to fill in
 */
static void handle_vote(ballot_t *b, const vote_msg_t *msg, reply_msg_t *rep)
{
    for (int i = 0; i < b->num_voters; i++)
    {
        if (strcmp(b->voters[i], msg->voter) == 0)
        {
            rep->ok = 0;
            snprintf(rep->text, REPLY_LEN, "Rejected: %s has already voted.\n", msg->voter);
            printf("[REJECT] %s (pid %d) tried to vote twice\n", msg->voter, (int)msg->pid);
            return;
        }
    }

    candidate_t *pick = NULL;
    for (int i = 0; i < b->num_cands; i++)
    {
        if (strcasecmp(b->cands[i].name, msg->candidate) == 0)
        {
            pick = &b->cands[i];
            break;
        }
    }
    if (pick == NULL)
    {
        rep->ok = 0;
        snprintf(rep->text, REPLY_LEN, "Rejected: '%s' is not on the ballot.\n", msg->candidate);
        printf("[REJECT] %s (pid %d) voted for unknown '%s'\n",
               msg->voter, (int)msg->pid, msg->candidate);
        return;
    }

    if (b->num_voters == b->voter_cap)
    {
        int new_cap = b->voter_cap == 0 ? 8 : b->voter_cap * 2;
        char (*tmp)[NAME_LEN] = realloc(b->voters, new_cap * sizeof(*tmp));
        if (tmp == NULL)
        {
            rep->ok = 0;
            snprintf(rep->text, REPLY_LEN, "Server error: out of memory.\n");
            return;
        }
        b->voters = tmp;
        b->voter_cap = new_cap;
    }

    snprintf(b->voters[b->num_voters], NAME_LEN, "%s", msg->voter);
    b->num_voters++;
    pick->votes++;

    snprintf(rep->text, REPLY_LEN, "Vote recorded: %s -> %s\n", msg->voter, pick->name);
    printf("[VOTE]   %s (pid %d) -> %s\n", msg->voter, (int)msg->pid, pick->name);
}

/**
 * @brief Formats the current tally and leader into a string.
 * @param b ballot state
 * @param buf output buffer
 * @param len buffer size
 */
static void build_results(const ballot_t *b, char *buf, size_t len)
{
    size_t used = snprintf(buf, len, "---- Results (%d votes) ----\n", b->num_voters);
    int best = 0;
    for (int i = 0; i < b->num_cands && used < len; i++)
    {
        used += snprintf(buf + used, len - used, "%-20s %d\n", b->cands[i].name, b->cands[i].votes);
        if (b->cands[i].votes > best)
        {
            best = b->cands[i].votes;
        }
    }

    if (used >= len)
    {
        return;
    }
    if (best == 0)
    {
        snprintf(buf + used, len - used, "No votes yet.\n");
        return;
    }

    int ties = 0;
    for (int i = 0; i < b->num_cands; i++)
    {
        if (b->cands[i].votes == best)
        {
            ties++;
        }
    }
    for (int i = 0; i < b->num_cands && used < len; i++)
    {
        if (b->cands[i].votes == best)
        {
            used += snprintf(buf + used, len - used, "%s: %s\n",
                             ties > 1 ? "Tied" : "Leader", b->cands[i].name);
        }
    }
}

/**
 * @brief Formats the list of candidates into a string.
 * @param b ballot state
 * @param buf output buffer
 * @param len buffer size
 */
static void build_list(const ballot_t *b, char *buf, size_t len)
{
    size_t used = snprintf(buf, len, "Candidates:\n");
    for (int i = 0; i < b->num_cands && used < len; i++)
    {
        used += snprintf(buf + used, len - used, "  %s\n", b->cands[i].name);
    }
}

/**
 * @brief Sends a reply to the private queue of the terminal with this pid.
 * @param pid pid of the voting terminal
 * @param rep reply to send
 */
static void send_reply(pid_t pid, const reply_msg_t *rep)
{
    char name[64];
    snprintf(name, sizeof(name), "%s%d", REPLY_PREFIX, (int)pid);

    mqd_t mq = mq_open(name, O_WRONLY | O_NONBLOCK);
    if (mq == (mqd_t)-1)
    {
        perror("reply mq_open");
        return;
    }
    if (mq_send(mq, (const char *)rep, sizeof(*rep), 0) == -1)
    {
        perror("reply mq_send");
    }
    mq_close(mq);
}

/**
 * @brief Writes the final results with a timestamp to a file.
 * @param path output file path
 * @param b ballot state
 * @return 0 on success, -1 on error
 */
static int write_results(const char *path, const ballot_t *b)
{
    FILE *fp = fopen(path, "w");
    if (fp == NULL)
    {
        perror(path);
        return -1;
    }

    time_t now = time(NULL);
    char text[REPLY_LEN];
    build_results(b, text, sizeof(text));
    fprintf(fp, "Election closed: %s", ctime(&now));
    fprintf(fp, "%s", text);
    fprintf(fp, "Voters:\n");
    for (int i = 0; i < b->num_voters; i++)
    {
        fprintf(fp, "  %s\n", b->voters[i]);
    }

    fclose(fp);
    return 0;
}

/**
 * @brief Frees all dynamic memory in the ballot.
 * @param b ballot to free
 */
static void free_ballot(ballot_t *b)
{
    free(b->cands);
    free(b->voters);
    b->cands = NULL;
    b->voters = NULL;
}
