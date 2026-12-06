    .setcpu 6
    .code
    .export __plus48
    .export __minus48

; JSR saves X at (S). The left operand is the following six bytes.
; The right operand and result are in __hireg:__cpu6_mid48:B.
; Move the saved X over the left operand so RSR consumes it.
; CPU6 function __plus48 begin
__plus48:
    lda 6(s)
    aab
    stb 6(s)
    lda 4(s)
    ldb (__cpu6_mid48)
    bnl add_middle
    aab
    ; INR preserves the carry from AAB. A wrapped word also carries.
    inr b
    bnz add_middle_done
    sl
    bra add_middle_done
add_middle:
    aab
add_middle_done:
    stb (__cpu6_mid48)
    lda 2(s)
    ldb (__hireg)
    bnl add_high
    ina
add_high:
    aab
    stb (__hireg)
    ldb 6(s)
    lda (s)
    sta 6(s)
    inr s,6
    rsr
; CPU6 function __plus48 end

; CPU6 function __minus48 begin
__minus48:
    lda 6(s)
    sab
    stb 6(s)
    lda 4(s)
    ldb (__cpu6_mid48)
    bl subtract_middle
    sab
    ; DCR preserves the link. A zero difference with borrow-in clears it.
    ori b,b
    bnz decrement_middle
    rl
decrement_middle:
    dcr b
    bra subtract_middle_done
subtract_middle:
    sab
subtract_middle_done:
    stb (__cpu6_mid48)
    lda 2(s)
    ldb (__hireg)
    bl subtract_high
    dca
subtract_high:
    sab
    stb (__hireg)
    ldb 6(s)
    lda (s)
    sta 6(s)
    inr s,6
    rsr
; CPU6 function __minus48 end
