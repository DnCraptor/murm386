\ frank-dev: the board's API from Forth (lang/forth/pf_frank.c has FK-SYM, FK-Z, CALL0..CALL4)
\ more arguments go through FKA! (store argument n) and FKCALL ( n fn -- result )
: CALL5 ( a b c d e fn -- r )  >r  4 fka! 3 fka! 2 fka! 1 fka! 0 fka!  5 r> fkcall ;
: CALL6 ( a b c d e f fn -- r )  >r  5 fka! 4 fka! 3 fka! 2 fka! 1 fka! 0 fka!  6 r> fkcall ;
: CALL7 ( a b c d e f g fn -- r )  >r  6 fka! 5 fka! 4 fka! 3 fka! 2 fka! 1 fka! 0 fka!  7 r> fkcall ;
\ a word for a firmware function: FK: fk_beep BEEP  then  660 80 BEEP CALL2
: FK: ( "cname" "name" -- )  bl parse fk-sym constant ;   \ (WORD would make the name upper case)
