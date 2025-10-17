CC = gcc
CFLAGS = -Wall -O2

all: flow

flow: flow.c
	$(CC) $(CFLAGS) flow.c -o flow

run-filecount:
	./flow filecount.flow doit

run-complicated:
	./flow complicated.flow shenanigan

run-errors:
	./flow errors.flow catch_errors

run-fileinput:
	./flow fileinput.flow process_pipe

clean:
	rm -f flow *.o
