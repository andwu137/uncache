FLAGS = -Wall -Wextra -Wpedantic

all: debug

release:
	gcc $(FLAGS) -O3 uncache.c -o uncache

debug:
	gcc $(FLAGS) -g -O0 uncache.c -o uncache
