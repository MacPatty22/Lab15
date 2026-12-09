CC = gcc
CFLAGS = -Wall -Wextra -g
LDLIBS = -lrt

all: voteserver vote

voteserver: voteserver.o
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

vote: vote.o
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

%.o: %.c vote_common.h
	$(CC) $(CFLAGS) -c $<

clean:
	rm -f *.o voteserver vote results.txt

.PHONY: all clean
