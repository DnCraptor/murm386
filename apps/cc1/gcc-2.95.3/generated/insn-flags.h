/* Generated automatically by the program `genflags'
from the machine description file `md'.  */

#define HAVE_movsi 1
#define HAVE_movhi 1
#define HAVE_movqi 1
#define HAVE_movdi 1
#define HAVE_movdf 1
#define HAVE_movsf 1
#define HAVE_zero_extendhisi2 1
#define HAVE_zero_extendqisi2 1
#define HAVE_extendhisi2 1
#define HAVE_extendqisi2 1
#define HAVE_extzv 1
#define HAVE_movstrqi 1
#define HAVE_movmem12b 1
#define HAVE_movmem8b 1
#define HAVE_adddi3 1
#define HAVE_addsi3 1
#define HAVE_subdi3 1
#define HAVE_subsi3 1
#define HAVE_mulsi3 1
#define HAVE_negsi2 1
#define HAVE_andsi3 1
#define HAVE_bicsi3 1
#define HAVE_iorsi3 1
#define HAVE_xorsi3 1
#define HAVE_one_cmplsi2 1
#define HAVE_ashlsi3 1
#define HAVE_ashrsi3 1
#define HAVE_lshrsi3 1
#define HAVE_rotrsi3 1
#define HAVE_cmpsi 1
#define HAVE_tstsi 1
#define HAVE_cmnsi 1
#define HAVE_jump 1
#define HAVE_beq 1
#define HAVE_bne 1
#define HAVE_bge 1
#define HAVE_ble 1
#define HAVE_bgt 1
#define HAVE_blt 1
#define HAVE_bgeu 1
#define HAVE_bleu 1
#define HAVE_bgtu 1
#define HAVE_bltu 1
#define HAVE_indirect_jump 1
#define HAVE_tablejump 1
#define HAVE_return (USE_RETURN)
#define HAVE_call 1
#define HAVE_call_value 1
#define HAVE_nop 1
#define HAVE_blockage 1
#define HAVE_prologue 1
#define HAVE_epilogue (! thumb_trivial_epilogue ())
#define HAVE_consttable_4 1
#define HAVE_consttable_8 1
#define HAVE_consttable_end 1
#define HAVE_align_4 1

#ifndef NO_MD_PROTOTYPES
extern rtx gen_movsi            PROTO((rtx, rtx));
extern rtx gen_movhi            PROTO((rtx, rtx));
extern rtx gen_movqi            PROTO((rtx, rtx));
extern rtx gen_movdi            PROTO((rtx, rtx));
extern rtx gen_movdf            PROTO((rtx, rtx));
extern rtx gen_movsf            PROTO((rtx, rtx));
extern rtx gen_zero_extendhisi2 PROTO((rtx, rtx));
extern rtx gen_zero_extendqisi2 PROTO((rtx, rtx));
extern rtx gen_extendhisi2      PROTO((rtx, rtx));
extern rtx gen_extendqisi2      PROTO((rtx, rtx));
extern rtx gen_extzv            PROTO((rtx, rtx, rtx, rtx));
extern rtx gen_movstrqi         PROTO((rtx, rtx, rtx, rtx));
extern rtx gen_movmem12b        PROTO((rtx, rtx));
extern rtx gen_movmem8b         PROTO((rtx, rtx));
extern rtx gen_adddi3           PROTO((rtx, rtx, rtx));
extern rtx gen_addsi3           PROTO((rtx, rtx, rtx));
extern rtx gen_subdi3           PROTO((rtx, rtx, rtx));
extern rtx gen_subsi3           PROTO((rtx, rtx, rtx));
extern rtx gen_mulsi3           PROTO((rtx, rtx, rtx));
extern rtx gen_negsi2           PROTO((rtx, rtx));
extern rtx gen_andsi3           PROTO((rtx, rtx, rtx));
extern rtx gen_bicsi3           PROTO((rtx, rtx, rtx));
extern rtx gen_iorsi3           PROTO((rtx, rtx, rtx));
extern rtx gen_xorsi3           PROTO((rtx, rtx, rtx));
extern rtx gen_one_cmplsi2      PROTO((rtx, rtx));
extern rtx gen_ashlsi3          PROTO((rtx, rtx, rtx));
extern rtx gen_ashrsi3          PROTO((rtx, rtx, rtx));
extern rtx gen_lshrsi3          PROTO((rtx, rtx, rtx));
extern rtx gen_rotrsi3          PROTO((rtx, rtx, rtx));
extern rtx gen_cmpsi            PROTO((rtx, rtx));
extern rtx gen_tstsi            PROTO((rtx));
extern rtx gen_cmnsi            PROTO((rtx, rtx));
extern rtx gen_jump             PROTO((rtx));
extern rtx gen_beq              PROTO((rtx));
extern rtx gen_bne              PROTO((rtx));
extern rtx gen_bge              PROTO((rtx));
extern rtx gen_ble              PROTO((rtx));
extern rtx gen_bgt              PROTO((rtx));
extern rtx gen_blt              PROTO((rtx));
extern rtx gen_bgeu             PROTO((rtx));
extern rtx gen_bleu             PROTO((rtx));
extern rtx gen_bgtu             PROTO((rtx));
extern rtx gen_bltu             PROTO((rtx));
extern rtx gen_indirect_jump    PROTO((rtx));
extern rtx gen_tablejump        PROTO((rtx, rtx));
extern rtx gen_return           PROTO((void));
extern rtx gen_nop              PROTO((void));
extern rtx gen_blockage         PROTO((void));
extern rtx gen_prologue         PROTO((void));
extern rtx gen_epilogue         PROTO((void));
extern rtx gen_consttable_4     PROTO((rtx));
extern rtx gen_consttable_8     PROTO((rtx));
extern rtx gen_consttable_end   PROTO((void));
extern rtx gen_align_4          PROTO((void));

#ifdef MD_CALL_PROTOTYPES
extern rtx gen_call             PROTO((rtx, rtx));
extern rtx gen_call_value       PROTO((rtx, rtx, rtx));

#else /* !MD_CALL_PROTOTYPES */
extern rtx gen_call ();
extern rtx gen_call_value ();
#endif /* !MD_CALL_PROTOTYPES */

#else  /* NO_MD_PROTOTYPES */
extern rtx gen_movsi ();
extern rtx gen_movhi ();
extern rtx gen_movqi ();
extern rtx gen_movdi ();
extern rtx gen_movdf ();
extern rtx gen_movsf ();
extern rtx gen_zero_extendhisi2 ();
extern rtx gen_zero_extendqisi2 ();
extern rtx gen_extendhisi2 ();
extern rtx gen_extendqisi2 ();
extern rtx gen_extzv ();
extern rtx gen_movstrqi ();
extern rtx gen_movmem12b ();
extern rtx gen_movmem8b ();
extern rtx gen_adddi3 ();
extern rtx gen_addsi3 ();
extern rtx gen_subdi3 ();
extern rtx gen_subsi3 ();
extern rtx gen_mulsi3 ();
extern rtx gen_negsi2 ();
extern rtx gen_andsi3 ();
extern rtx gen_bicsi3 ();
extern rtx gen_iorsi3 ();
extern rtx gen_xorsi3 ();
extern rtx gen_one_cmplsi2 ();
extern rtx gen_ashlsi3 ();
extern rtx gen_ashrsi3 ();
extern rtx gen_lshrsi3 ();
extern rtx gen_rotrsi3 ();
extern rtx gen_cmpsi ();
extern rtx gen_tstsi ();
extern rtx gen_cmnsi ();
extern rtx gen_jump ();
extern rtx gen_beq ();
extern rtx gen_bne ();
extern rtx gen_bge ();
extern rtx gen_ble ();
extern rtx gen_bgt ();
extern rtx gen_blt ();
extern rtx gen_bgeu ();
extern rtx gen_bleu ();
extern rtx gen_bgtu ();
extern rtx gen_bltu ();
extern rtx gen_indirect_jump ();
extern rtx gen_tablejump ();
extern rtx gen_return ();
extern rtx gen_nop ();
extern rtx gen_blockage ();
extern rtx gen_prologue ();
extern rtx gen_epilogue ();
extern rtx gen_consttable_4 ();
extern rtx gen_consttable_8 ();
extern rtx gen_consttable_end ();
extern rtx gen_align_4 ();
extern rtx gen_call ();
extern rtx gen_call_value ();
#endif  /* NO_MD_PROTOTYPES */
