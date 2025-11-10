#!/usr/bin/env bats

load test_helper

@test "court-message" {
    TMP_SOCKET=`mktemp`
    run bash -c "rm $TMP_SOCKET"
    run bash -c "./crieur $TMP_SOCKET" &
    PID=`echo $!`
    run bash -c "sleep 2 && kill $PID" &
    run bash -c "tests/client_simple $TMP_SOCKET"
    checki 0 <<FIN
(9) = ABCDEF!!!
FIN
}

@test "socket-mauvais-path" {
    run ./crieur /does/not/exists/definitely/not/pinky/swear
    [ "$status" -eq 1 ]
}
