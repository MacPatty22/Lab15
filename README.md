# Lab 15 - Voting Machine

**Course:** CPE 2600 - Systems Programming
**Section:** 1XX
**Author:** Mac Patterson

## Purpose

A voting machine made of two programs:

- `voteserver` is the ballot box. It reads the list of candidates from a file, waits for votes from any number of terminals, rejects duplicate voters and unknown candidates, and writes the final results to a file when the polls close (Ctrl+C).
- `vote` is a voting terminal. Run it from as many terminals as you want to cast a vote, list the candidates, or see the current tally.

## New technique: POSIX message queues

The terminals talk to the server with POSIX message queues (`mq_open`, `mq_send`, `mq_receive`, `mq_timedreceive`, `mq_unlink`), an IPC method not used in earlier labs.

- The server owns one public queue, `/vote_server`. Every terminal sends its request there.
- Each terminal creates its own private reply queue, `/vote_reply_<pid>`, so the server can answer only that terminal.
- The terminal waits at most 3 seconds for a reply, so it never hangs if the server dies.

Other course topics used: `getopt` for arguments, `sigaction` for a clean shutdown on Ctrl+C, dynamic memory (`realloc` arrays for candidates and voters), and file I/O (candidate input file, results output file).

## Building

```
make        # builds voteserver and vote
make clean  # removes build output and results.txt
```

## Input file

`candidates.txt` holds one candidate name per line. Blank lines are ignored. A sample file with three candidates is included.

## Usage

```
./voteserver [-c candidates_file] [-o results_file]
./vote -c candidate [-u voter_name]   cast a vote
./vote -l                             list candidates
./vote -r                             show current results
```

Defaults: `-c candidates.txt`, `-o results.txt`. The voter name defaults to your login name, `-u` overrides it (useful for demoing several voters on one laptop). Candidate names are not case sensitive.

## Sample run

Terminal 1:
```
$ ./voteserver
Polls are open with 3 candidates. Press Ctrl+C to close.
[VOTE]   mac (pid 580) -> Alice
[VOTE]   veronika (pid 581) -> Bob
[REJECT] mac (pid 582) tried to vote twice
[REJECT] ethan (pid 583) voted for unknown 'Dave'
[VOTE]   ethan (pid 584) -> Bob
[VOTE]   turney (pid 586) -> Charlie
^C
Polls closed.
---- Results (4 votes) ----
Alice                1
Bob                  2
Charlie              1
Leader: Bob
Results saved to results.txt
```

Terminals 2, 3, ...:
```
$ ./vote -l
Candidates:
  Alice
  Bob
  Charlie
$ ./vote -c alice -u mac
Vote recorded: mac -> Alice
$ ./vote -c bob -u mac
Rejected: mac has already voted.
$ ./vote -c Dave -u ethan
Rejected: 'Dave' is not on the ballot.
$ ./vote -r
---- Results (3 votes) ----
Alice                1
Bob                  2
Charlie              0
Leader: Bob
```

`results.txt` after closing:
```
Election closed: Wed Dec  9 09:36:11 2026
---- Results (4 votes) ----
Alice                1
Bob                  2
Charlie              1
Leader: Bob
Voters:
  mac
  veronika
  ethan
  turney
```

## Memory check

```
$ valgrind --leak-check=full ./voteserver
...
All heap blocks were freed -- no leaks are possible
ERROR SUMMARY: 0 errors from 0 contexts
```
