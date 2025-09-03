shell: main.c parser.c
	gcc -std=c99 -g -o shell main.c

clean: 
	rm shell
