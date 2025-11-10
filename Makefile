crieur: crieur.c src/*.c
	mkdir -p tests
	gcc -std=c17 -std=gnu11 -o crieur crieur.c
	gcc src/client_simple.c -o tests/client_simple

test: crieur
	bats public.bats
	
clean:
	test -x crieur && rm crieur
	test -e ./tests && rm -fr ./tests
