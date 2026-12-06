    .setcpu 6
    .code
    .export _sum16
    .export _copy8
    .export _find8

; CPU6 function _sum16 begin
_sum16:
    ldb 4(s)
    bz sum_done
    push xh,yl
    xfr b,x
    ldw y,6(s)
    clr b
sum_loop:
    lda (y+)
    aab
    dcx
    bnz sum_loop
    pop xh,yl
sum_done:
    rsr
; CPU6 function _sum16 end

; CPU6 function _copy8 begin
_copy8:
    lda 6(s)
    bz copy_done
    push yh,yl
    ldw y,4(s)
    ldb 6(s)
    dca
    cpy
    pop yh,yl
copy_done:
    rsr
; CPU6 function _copy8 end

; CPU6 function _find8 begin
_find8:
    ldb 4(s)
    bz find_done
    push xh,yl
    xfr b,x
    ldw y,6(s)
    ldbb 11(s)
find_loop:
    ldab (y+)
    subb bl,al
    bz find_hit
    dcx
    bnz find_loop
    clr b
    bra find_exit
find_hit:
    xfr y,b
    dcr b
find_exit:
    pop xh,yl
find_done:
    rsr
; CPU6 function _find8 end
