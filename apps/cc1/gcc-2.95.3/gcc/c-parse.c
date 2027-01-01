#define YYTOKENTYPE 1   /* frank-dev: tools/gcc295/parser.sh */
/* A Bison parser, made by GNU Bison 1.875d.  */

/* Skeleton parser for Yacc-like parsing with Bison,
   Copyright (C) 1984, 1989, 1990, 2000, 2001, 2002, 2003, 2004 Free Software Foundation, Inc.

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2, or (at your option)
   any later version.

   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.

   You should have received a copy of the GNU General Public License
   along with this program; if not, write to the Free Software
   Foundation, Inc., 59 Temple Place - Suite 330,
   Boston, MA 02111-1307, USA.  */

/* As a special exception, when this file is copied by Bison into a
   Bison output file, you may use that output file without restriction.
   This special exception was added by the Free Software Foundation
   in version 1.24 of Bison.  */

/* Written by Richard Stallman by simplifying the original so called
   ``semantic'' parser.  */

/* All symbols defined below should begin with yy or YY, to avoid
   infringing on user name space.  This should be done even for local
   variables, as they might otherwise be expanded by user macros.
   There are some unavoidable exceptions within include files to
   define necessary library symbols; they are noted "INFRINGES ON
   USER NAME SPACE" below.  */

/* Identify Bison output.  */
#define YYBISON 1

/* Skeleton name.  */
#define YYSKELETON_NAME "yacc.c"

/* Pure parsers.  */
#define YYPURE 0

/* Using locations.  */
#define YYLSP_NEEDED 0



/* Tokens.  */
#ifndef YYTOKENTYPE
# define YYTOKENTYPE
   /* Put the tokens into the symbol table, so that GDB and other debuggers
      know about them.  */
   enum yytokentype {
     IDENTIFIER = 258,
     TYPENAME = 259,
     SCSPEC = 260,
     TYPESPEC = 261,
     TYPE_QUAL = 262,
     CONSTANT = 263,
     STRING = 264,
     ELLIPSIS = 265,
     SIZEOF = 266,
     ENUM = 267,
     STRUCT = 268,
     UNION = 269,
     IF = 270,
     ELSE = 271,
     WHILE = 272,
     DO = 273,
     FOR = 274,
     SWITCH = 275,
     CASE = 276,
     DEFAULT = 277,
     BREAK = 278,
     CONTINUE = 279,
     RETURN = 280,
     GOTO = 281,
     ASM_KEYWORD = 282,
     TYPEOF = 283,
     ALIGNOF = 284,
     ATTRIBUTE = 285,
     EXTENSION = 286,
     LABEL = 287,
     REALPART = 288,
     IMAGPART = 289,
     ASSIGN = 290,
     OROR = 291,
     ANDAND = 292,
     EQCOMPARE = 293,
     ARITHCOMPARE = 294,
     RSHIFT = 295,
     LSHIFT = 296,
     MINUSMINUS = 297,
     PLUSPLUS = 298,
     UNARY = 299,
     HYPERUNARY = 300,
     POINTSAT = 301,
     INTERFACE = 302,
     IMPLEMENTATION = 303,
     END = 304,
     SELECTOR = 305,
     DEFS = 306,
     ENCODE = 307,
     CLASSNAME = 308,
     PUBLIC = 309,
     PRIVATE = 310,
     PROTECTED = 311,
     PROTOCOL = 312,
     OBJECTNAME = 313,
     CLASS = 314,
     ALIAS = 315,
     OBJC_STRING = 316
   };
#endif
#define IDENTIFIER 258
#define TYPENAME 259
#define SCSPEC 260
#define TYPESPEC 261
#define TYPE_QUAL 262
#define CONSTANT 263
#define STRING 264
#define ELLIPSIS 265
#define SIZEOF 266
#define ENUM 267
#define STRUCT 268
#define UNION 269
#define IF 270
#define ELSE 271
#define WHILE 272
#define DO 273
#define FOR 274
#define SWITCH 275
#define CASE 276
#define DEFAULT 277
#define BREAK 278
#define CONTINUE 279
#define RETURN 280
#define GOTO 281
#define ASM_KEYWORD 282
#define TYPEOF 283
#define ALIGNOF 284
#define ATTRIBUTE 285
#define EXTENSION 286
#define LABEL 287
#define REALPART 288
#define IMAGPART 289
#define ASSIGN 290
#define OROR 291
#define ANDAND 292
#define EQCOMPARE 293
#define ARITHCOMPARE 294
#define RSHIFT 295
#define LSHIFT 296
#define MINUSMINUS 297
#define PLUSPLUS 298
#define UNARY 299
#define HYPERUNARY 300
#define POINTSAT 301
#define INTERFACE 302
#define IMPLEMENTATION 303
#define END 304
#define SELECTOR 305
#define DEFS 306
#define ENCODE 307
#define CLASSNAME 308
#define PUBLIC 309
#define PRIVATE 310
#define PROTECTED 311
#define PROTOCOL 312
#define OBJECTNAME 313
#define CLASS 314
#define ALIAS 315
#define OBJC_STRING 316




/* Copy the first part of user declarations.  */
#line 58 "c-parse.y"

#include "config.h"
#include "system.h"
#include <setjmp.h>

#include "tree.h"
#include "input.h"
#include "c-lex.h"
#include "c-tree.h"
#include "flags.h"
#include "output.h"
#include "toplev.h"

#ifdef MULTIBYTE_CHARS
#include <locale.h>
#endif


/* Since parsers are distinct for each language, put the language string
   definition here.  */
char *language_string = "GNU C";

/* Like YYERROR but do call yyerror.  */
#define YYERROR1 { yyerror ("syntax error"); YYERROR; }

/* Cause the `yydebug' variable to be defined.  */
#define YYDEBUG 1


/* Enabling traces.  */
#ifndef YYDEBUG
# define YYDEBUG 0
#endif

/* Enabling verbose error messages.  */
#ifdef YYERROR_VERBOSE
# undef YYERROR_VERBOSE
# define YYERROR_VERBOSE 1
#else
# define YYERROR_VERBOSE 0
#endif

#if ! defined (YYSTYPE) && ! defined (YYSTYPE_IS_DECLARED)
#line 89 "c-parse.y"
typedef union YYSTYPE {long itype; tree ttype; enum tree_code code;
	char *filename; int lineno; int ends_in_label; } YYSTYPE;
/* Line 191 of yacc.c.  */
#line 230 "c-parse.c"
# define yystype YYSTYPE /* obsolescent; will be withdrawn */
# define YYSTYPE_IS_DECLARED 1
# define YYSTYPE_IS_TRIVIAL 1
#endif



/* Copy the second part of user declarations.  */
#line 206 "c-parse.y"

/* Number of statements (loosely speaking) and compound statements 
   seen so far.  */
static int stmt_count;
static int compstmt_count;
  
/* Input file and line number of the end of the body of last simple_if;
   used by the stmt-rule immediately after simple_if returns.  */
static char *if_stmt_file;
static int if_stmt_line;

/* List of types and structure classes of the current declaration.  */
static tree current_declspecs = NULL_TREE;
static tree prefix_attributes = NULL_TREE;

/* Stack of saved values of current_declspecs and prefix_attributes.  */
static tree declspec_stack;

/* 1 if we explained undeclared var errors.  */
static int undeclared_variable_notice;


/* Tell yyparse how to print a token's value, if yydebug is set.  */

#define YYPRINT(FILE,YYCHAR,YYLVAL) yyprint(FILE,YYCHAR,YYLVAL)
extern void yyprint			PROTO ((FILE *, int, YYSTYPE));


/* Line 214 of yacc.c.  */
#line 269 "c-parse.c"

#if ! defined (yyoverflow) || YYERROR_VERBOSE

# ifndef YYFREE
#  define YYFREE free
# endif
# ifndef YYMALLOC
#  define YYMALLOC malloc
# endif

/* The parser invokes alloca or malloc; define the necessary symbols.  */

# ifdef YYSTACK_USE_ALLOCA
#  if YYSTACK_USE_ALLOCA
#   define YYSTACK_ALLOC alloca
#  endif
# else
#  if defined (alloca) || defined (_ALLOCA_H)
#   define YYSTACK_ALLOC alloca
#  else
#   ifdef __GNUC__
#    define YYSTACK_ALLOC __builtin_alloca
#   endif
#  endif
# endif

# ifdef YYSTACK_ALLOC
   /* Pacify GCC's `empty if-body' warning. */
#  define YYSTACK_FREE(Ptr) do { /* empty */; } while (0)
# else
#  if defined (__STDC__) || defined (__cplusplus)
#   include <stdlib.h> /* INFRINGES ON USER NAME SPACE */
#   define YYSIZE_T size_t
#  endif
#  define YYSTACK_ALLOC YYMALLOC
#  define YYSTACK_FREE YYFREE
# endif
#endif /* ! defined (yyoverflow) || YYERROR_VERBOSE */


#if (! defined (yyoverflow) \
     && (! defined (__cplusplus) \
	 || (defined (YYSTYPE_IS_TRIVIAL) && YYSTYPE_IS_TRIVIAL)))

/* A type that is properly aligned for any stack member.  */
union yyalloc
{
  short int yyss;
  YYSTYPE yyvs;
  };

/* The size of the maximum gap between one aligned stack and the next.  */
# define YYSTACK_GAP_MAXIMUM (sizeof (union yyalloc) - 1)

/* The size of an array large to enough to hold all stacks, each with
   N elements.  */
# define YYSTACK_BYTES(N) \
     ((N) * (sizeof (short int) + sizeof (YYSTYPE))			\
      + YYSTACK_GAP_MAXIMUM)

/* Copy COUNT objects from FROM to TO.  The source and destination do
   not overlap.  */
# ifndef YYCOPY
#  if defined (__GNUC__) && 1 < __GNUC__
#   define YYCOPY(To, From, Count) \
      __builtin_memcpy (To, From, (Count) * sizeof (*(From)))
#  else
#   define YYCOPY(To, From, Count)		\
      do					\
	{					\
	  register YYSIZE_T yyi;		\
	  for (yyi = 0; yyi < (Count); yyi++)	\
	    (To)[yyi] = (From)[yyi];		\
	}					\
      while (0)
#  endif
# endif

/* Relocate STACK from its old location to the new one.  The
   local variables YYSIZE and YYSTACKSIZE give the old and new number of
   elements in the stack, and YYPTR gives the new location of the
   stack.  Advance YYPTR to a properly aligned location for the next
   stack.  */
# define YYSTACK_RELOCATE(Stack)					\
    do									\
      {									\
	YYSIZE_T yynewbytes;						\
	YYCOPY (&yyptr->Stack, Stack, yysize);				\
	Stack = &yyptr->Stack;						\
	yynewbytes = yystacksize * sizeof (*Stack) + YYSTACK_GAP_MAXIMUM; \
	yyptr += yynewbytes / sizeof (*yyptr);				\
      }									\
    while (0)

#endif

#if defined (__STDC__) || defined (__cplusplus)
   typedef signed char yysigned_char;
#else
   typedef short int yysigned_char;
#endif

/* YYFINAL -- State number of the termination state. */
#define YYFINAL  4
/* YYLAST -- Last index in YYTABLE.  */
#define YYLAST   2546

/* YYNTOKENS -- Number of terminals. */
#define YYNTOKENS  84
/* YYNNTS -- Number of nonterminals. */
#define YYNNTS  161
/* YYNRULES -- Number of rules. */
#define YYNRULES  410
/* YYNRULES -- Number of states. */
#define YYNSTATES  704

/* YYTRANSLATE(YYLEX) -- Bison symbol number corresponding to YYLEX.  */
#define YYUNDEFTOK  2
#define YYMAXUTOK   316

#define YYTRANSLATE(YYX) 						\
  ((unsigned int) (YYX) <= YYMAXUTOK ? yytranslate[YYX] : YYUNDEFTOK)

/* YYTRANSLATE[YYLEX] -- Bison symbol number corresponding to YYLEX.  */
static const unsigned char yytranslate[] =
{
       0,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,    80,     2,     2,     2,    52,    43,     2,
      58,    76,    50,    48,    81,    49,    57,    51,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,    38,    77,
       2,    35,     2,    37,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,    59,     2,    83,    42,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,    82,    41,    78,    79,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     2,     2,     2,     2,
       2,     2,     2,     2,     2,     2,     1,     2,     3,     4,
       5,     6,     7,     8,     9,    10,    11,    12,    13,    14,
      15,    16,    17,    18,    19,    20,    21,    22,    23,    24,
      25,    26,    27,    28,    29,    30,    31,    32,    33,    34,
      36,    39,    40,    44,    45,    46,    47,    53,    54,    55,
      56,    60,    61,    62,    63,    64,    65,    66,    67,    68,
      69,    70,    71,    72,    73,    74,    75
};

#if YYDEBUG
/* YYPRHS[YYN] -- Index of the first RHS symbol of rule number YYN in
   YYRHS.  */
static const unsigned short int yyprhs[] =
{
       0,     0,     3,     4,     6,     7,    10,    11,    15,    17,
      19,    25,    28,    32,    37,    42,    45,    48,    51,    54,
      56,    57,    58,    66,    71,    72,    73,    81,    86,    87,
      88,    95,    99,   101,   103,   105,   107,   109,   111,   113,
     115,   117,   119,   120,   122,   124,   128,   130,   133,   136,
     139,   142,   145,   150,   153,   158,   161,   164,   166,   168,
     170,   175,   176,   184,   186,   190,   194,   198,   202,   206,
     210,   214,   218,   222,   226,   230,   234,   235,   240,   241,
     246,   247,   248,   256,   257,   263,   267,   271,   273,   275,
     277,   281,   285,   286,   291,   296,   301,   305,   309,   312,
     315,   317,   320,   321,   323,   326,   330,   332,   334,   337,
     340,   345,   350,   353,   356,   360,   362,   364,   367,   370,
     371,   372,   377,   382,   386,   390,   393,   396,   399,   402,
     406,   407,   410,   413,   416,   419,   423,   424,   427,   430,
     432,   434,   437,   440,   442,   444,   447,   450,   453,   457,
     458,   461,   463,   465,   467,   472,   477,   479,   481,   483,
     485,   489,   491,   495,   496,   501,   502,   509,   513,   514,
     521,   525,   526,   528,   530,   533,   540,   542,   546,   547,
     549,   554,   561,   566,   568,   570,   572,   574,   576,   577,
     582,   584,   585,   588,   590,   594,   598,   601,   602,   607,
     609,   610,   615,   617,   619,   621,   624,   627,   633,   637,
     638,   639,   645,   646,   647,   653,   655,   657,   661,   665,
     670,   674,   678,   682,   684,   688,   693,   698,   702,   706,
     710,   712,   716,   720,   724,   729,   734,   738,   742,   744,
     746,   749,   751,   754,   756,   759,   760,   768,   774,   777,
     778,   786,   792,   795,   796,   805,   806,   814,   817,   818,
     820,   821,   823,   825,   828,   829,   833,   836,   840,   842,
     846,   848,   850,   853,   855,   859,   864,   871,   877,   879,
     883,   885,   887,   891,   894,   897,   898,   900,   902,   905,
     906,   909,   913,   917,   920,   924,   929,   933,   936,   940,
     943,   947,   949,   951,   954,   957,   960,   961,   963,   966,
     967,   968,   970,   972,   975,   979,   981,   984,   986,   989,
     996,  1002,  1008,  1011,  1014,  1019,  1020,  1025,  1026,  1027,
    1031,  1036,  1040,  1042,  1044,  1046,  1048,  1051,  1052,  1057,
    1059,  1063,  1064,  1065,  1073,  1079,  1082,  1083,  1084,  1085,
    1098,  1099,  1100,  1101,  1114,  1115,  1122,  1125,  1128,  1131,
    1135,  1142,  1151,  1162,  1175,  1179,  1184,  1186,  1188,  1189,
    1196,  1200,  1206,  1209,  1213,  1214,  1216,  1217,  1219,  1220,
    1222,  1224,  1228,  1233,  1235,  1239,  1240,  1243,  1246,  1247,
    1252,  1255,  1256,  1258,  1260,  1264,  1266,  1270,  1275,  1280,
    1285,  1290,  1295,  1296,  1299,  1301,  1304,  1306,  1310,  1312,
    1316
};

/* YYRHS -- A `-1'-separated list of the rules' RHS. */
static const short int yyrhs[] =
{
      85,     0,    -1,    -1,    86,    -1,    -1,    87,    89,    -1,
      -1,    86,    88,    89,    -1,    91,    -1,    90,    -1,    27,
      58,   100,    76,    77,    -1,   244,    89,    -1,   123,   137,
      77,    -1,   130,   123,   137,    77,    -1,   126,   123,   136,
      77,    -1,   130,    77,    -1,   126,    77,    -1,     1,    77,
      -1,     1,    78,    -1,    77,    -1,    -1,    -1,   126,   123,
     165,    92,   117,    93,   199,    -1,   126,   123,   165,     1,
      -1,    -1,    -1,   130,   123,   168,    94,   117,    95,   199,
      -1,   130,   123,   168,     1,    -1,    -1,    -1,   123,   168,
      96,   117,    97,   199,    -1,   123,   168,     1,    -1,     3,
      -1,     4,    -1,    43,    -1,    49,    -1,    48,    -1,    54,
      -1,    53,    -1,    79,    -1,    80,    -1,   102,    -1,    -1,
     102,    -1,   108,    -1,   102,    81,   108,    -1,   114,    -1,
      50,   106,    -1,   244,   106,    -1,    99,   106,    -1,    40,
      98,    -1,   104,   103,    -1,   104,    58,   186,    76,    -1,
     105,   103,    -1,   105,    58,   186,    76,    -1,    33,   106,
      -1,    34,   106,    -1,    11,    -1,    29,    -1,   103,    -1,
      58,   186,    76,   106,    -1,    -1,    58,   186,    76,    82,
     107,   151,    78,    -1,   106,    -1,   108,    48,   108,    -1,
     108,    49,   108,    -1,   108,    50,   108,    -1,   108,    51,
     108,    -1,   108,    52,   108,    -1,   108,    47,   108,    -1,
     108,    46,   108,    -1,   108,    45,   108,    -1,   108,    44,
     108,    -1,   108,    43,   108,    -1,   108,    41,   108,    -1,
     108,    42,   108,    -1,    -1,   108,    40,   109,   108,    -1,
      -1,   108,    39,   110,   108,    -1,    -1,    -1,   108,    37,
     111,   100,    38,   112,   108,    -1,    -1,   108,    37,   113,
      38,   108,    -1,   108,    35,   108,    -1,   108,    36,   108,
      -1,     3,    -1,     8,    -1,   116,    -1,    58,   100,    76,
      -1,    58,     1,    76,    -1,    -1,    58,   115,   201,    76,
      -1,   114,    58,   101,    76,    -1,   114,    59,   100,    83,
      -1,   114,    57,    98,    -1,   114,    60,    98,    -1,   114,
      54,    -1,   114,    53,    -1,     9,    -1,   116,     9,    -1,
      -1,   119,    -1,   119,    10,    -1,   206,   207,   120,    -1,
     118,    -1,   194,    -1,   119,   118,    -1,   118,   194,    -1,
     128,   123,   136,    77,    -1,   131,   123,   137,    77,    -1,
     128,    77,    -1,   131,    77,    -1,   206,   207,   125,    -1,
     121,    -1,   194,    -1,   122,   121,    -1,   121,   194,    -1,
      -1,    -1,   126,   123,   136,    77,    -1,   130,   123,   137,
      77,    -1,   126,   123,   159,    -1,   130,   123,   162,    -1,
     126,    77,    -1,   130,    77,    -1,   244,   125,    -1,   134,
     127,    -1,   130,   134,   127,    -1,    -1,   127,   135,    -1,
     127,     5,    -1,   127,   144,    -1,   134,   129,    -1,   131,
     134,   129,    -1,    -1,   129,   135,    -1,   129,     5,    -1,
     131,    -1,   144,    -1,   130,   131,    -1,   130,   144,    -1,
       7,    -1,     5,    -1,   131,     7,    -1,   131,     5,    -1,
     134,   133,    -1,   188,   134,   133,    -1,    -1,   133,   135,
      -1,     6,    -1,   172,    -1,     4,    -1,    28,    58,   100,
      76,    -1,    28,    58,   186,    76,    -1,     6,    -1,     7,
      -1,   172,    -1,   139,    -1,   136,    81,   139,    -1,   141,
      -1,   137,    81,   139,    -1,    -1,    27,    58,   116,    76,
      -1,    -1,   165,   138,   143,    35,   140,   149,    -1,   165,
     138,   143,    -1,    -1,   168,   138,   143,    35,   142,   149,
      -1,   168,   138,   143,    -1,    -1,   144,    -1,   145,    -1,
     144,   145,    -1,    30,    58,    58,   146,    76,    76,    -1,
     147,    -1,   146,    81,   147,    -1,    -1,   148,    -1,   148,
      58,     3,    76,    -1,   148,    58,     3,    81,   102,    76,
      -1,   148,    58,   101,    76,    -1,    98,    -1,     5,    -1,
       6,    -1,     7,    -1,   108,    -1,    -1,    82,   150,   151,
      78,    -1,     1,    -1,    -1,   152,   177,    -1,   153,    -1,
     152,    81,   153,    -1,   157,    35,   155,    -1,   158,   155,
      -1,    -1,    98,    38,   154,   155,    -1,   155,    -1,    -1,
      82,   156,   151,    78,    -1,   108,    -1,     1,    -1,   158,
      -1,   157,   158,    -1,    57,    98,    -1,    59,   108,    10,
     108,    83,    -1,    59,   108,    83,    -1,    -1,    -1,   165,
     160,   117,   161,   201,    -1,    -1,    -1,   168,   163,   117,
     164,   201,    -1,   166,    -1,   168,    -1,    58,   166,    76,
      -1,   166,    58,   239,    -1,   166,    59,   100,    83,    -1,
     166,    59,    83,    -1,    50,   189,   166,    -1,   144,   124,
     166,    -1,     4,    -1,   167,    58,   239,    -1,   167,    59,
      50,    83,    -1,   167,    59,   100,    83,    -1,   167,    59,
      83,    -1,    50,   189,   167,    -1,   144,   124,   167,    -1,
       4,    -1,   168,    58,   239,    -1,    58,   168,    76,    -1,
      50,   189,   168,    -1,   168,    59,    50,    83,    -1,   168,
      59,   100,    83,    -1,   168,    59,    83,    -1,   144,   124,
     168,    -1,     3,    -1,    13,    -1,    13,   144,    -1,    14,
      -1,    14,   144,    -1,    12,    -1,    12,   144,    -1,    -1,
     169,    98,    82,   173,   179,    78,   143,    -1,   169,    82,
     179,    78,   143,    -1,   169,    98,    -1,    -1,   170,    98,
      82,   174,   179,    78,   143,    -1,   170,    82,   179,    78,
     143,    -1,   170,    98,    -1,    -1,   171,    98,    82,   175,
     184,   178,    78,   143,    -1,    -1,   171,    82,   176,   184,
     178,    78,   143,    -1,   171,    98,    -1,    -1,    81,    -1,
      -1,    81,    -1,   180,    -1,   180,   181,    -1,    -1,   180,
     181,    77,    -1,   180,    77,    -1,   132,   123,   182,    -1,
     132,    -1,   188,   123,   182,    -1,   188,    -1,     1,    -1,
     244,   181,    -1,   183,    -1,   182,    81,   183,    -1,   206,
     207,   165,   143,    -1,   206,   207,   165,    38,   108,   143,
      -1,   206,   207,    38,   108,   143,    -1,   185,    -1,   184,
      81,   185,    -1,     1,    -1,    98,    -1,    98,    35,   108,
      -1,   132,   187,    -1,   188,   187,    -1,    -1,   190,    -1,
       7,    -1,   188,     7,    -1,    -1,   189,     7,    -1,    58,
     190,    76,    -1,    50,   189,   190,    -1,    50,   189,    -1,
     190,    58,   232,    -1,   190,    59,   100,    83,    -1,   190,
      59,    83,    -1,    58,   232,    -1,    59,   100,    83,    -1,
      59,    83,    -1,   144,   124,   190,    -1,   192,    -1,   209,
      -1,   192,   209,    -1,   192,   194,    -1,   192,   121,    -1,
      -1,   191,    -1,     1,    77,    -1,    -1,    -1,   197,    -1,
     198,    -1,   197,   198,    -1,    32,   243,    77,    -1,   201,
      -1,     1,   201,    -1,    82,    -1,   200,    78,    -1,   200,
     195,   196,   122,   193,    78,    -1,   200,   195,   196,     1,
      78,    -1,   200,   195,   196,   191,    78,    -1,   203,   208,
      -1,   203,     1,    -1,    15,    58,   100,    76,    -1,    -1,
      18,   205,   208,    17,    -1,    -1,    -1,   206,   207,   211,
      -1,   206,   207,   225,   208,    -1,   206,   207,   210,    -1,
     211,    -1,   225,    -1,   201,    -1,   222,    -1,   100,    77,
      -1,    -1,   202,    16,   212,   208,    -1,   202,    -1,   202,
      16,     1,    -1,    -1,    -1,    17,   213,    58,   100,    76,
     214,   208,    -1,   204,    58,   100,    76,    77,    -1,   204,
       1,    -1,    -1,    -1,    -1,    19,    58,   227,    77,   215,
     227,    77,   216,   227,    76,   217,   208,    -1,    -1,    -1,
      -1,    19,    58,   195,   121,   218,   227,    77,   219,   227,
      76,   220,   208,    -1,    -1,    20,    58,   100,    76,   221,
     208,    -1,    23,    77,    -1,    24,    77,    -1,    25,    77,
      -1,    25,   100,    77,    -1,    27,   226,    58,   100,    76,
      77,    -1,    27,   226,    58,   100,    38,   228,    76,    77,
      -1,    27,   226,    58,   100,    38,   228,    38,   228,    76,
      77,    -1,    27,   226,    58,   100,    38,   228,    38,   228,
      38,   231,    76,    77,    -1,    26,    98,    77,    -1,    26,
      50,   100,    77,    -1,    77,    -1,   223,    -1,    -1,    19,
      58,   114,    76,   224,   208,    -1,    21,   108,    38,    -1,
      21,   108,    10,   108,    38,    -1,    22,    38,    -1,    98,
      38,   143,    -1,    -1,     7,    -1,    -1,   100,    -1,    -1,
     229,    -1,   230,    -1,   229,    81,   230,    -1,     9,    58,
     100,    76,    -1,   116,    -1,   231,    81,   116,    -1,    -1,
     233,   234,    -1,   236,    76,    -1,    -1,   237,    77,   235,
     234,    -1,     1,    76,    -1,    -1,    10,    -1,   237,    -1,
     237,    81,    10,    -1,   238,    -1,   237,    81,   238,    -1,
     126,   123,   167,   143,    -1,   126,   123,   168,   143,    -1,
     126,   123,   187,   143,    -1,   130,   123,   168,   143,    -1,
     130,   123,   187,   143,    -1,    -1,   240,   241,    -1,   234,
      -1,   242,    76,    -1,     3,    -1,   242,    81,     3,    -1,
      98,    -1,   243,    81,    98,    -1,    31,    -1
};

/* YYRLINE[YYN] -- source line where rule number YYN was defined.  */
static const unsigned short int yyrline[] =
{
       0,   236,   236,   240,   255,   255,   256,   256,   260,   261,
     262,   270,   275,   285,   290,   295,   297,   299,   300,   301,
     308,   313,   307,   320,   326,   331,   325,   338,   344,   349,
     343,   356,   364,   365,   368,   370,   372,   374,   376,   378,
     380,   384,   390,   391,   395,   397,   402,   403,   406,   409,
     413,   441,   447,   450,   453,   456,   458,   463,   467,   471,
     472,   476,   475,   507,   508,   510,   512,   514,   516,   518,
     520,   522,   524,   526,   528,   530,   533,   532,   539,   538,
     545,   548,   544,   554,   553,   563,   571,   583,   681,   682,
     684,   690,   693,   692,   729,   731,   733,   737,   743,   745,
     751,   752,   757,   759,   760,   771,   776,   777,   778,   779,
     787,   792,   797,   800,   809,   814,   815,   816,   817,   825,
     836,   840,   845,   850,   855,   860,   862,   864,   874,   876,
     881,   882,   884,   889,   894,   896,   902,   903,   905,   918,
     920,   922,   924,   929,   932,   934,   937,   951,   953,   958,
     959,   967,   968,   969,   973,   975,   981,   982,   983,   987,
     988,   992,   993,   998,   999,  1007,  1006,  1014,  1023,  1022,
    1031,  1040,  1041,  1046,  1048,  1053,  1058,  1060,  1066,  1067,
    1069,  1071,  1073,  1081,  1082,  1083,  1084,  1090,  1092,  1091,
    1104,  1111,  1113,  1117,  1118,  1124,  1125,  1127,  1126,  1129,
    1134,  1133,  1137,  1139,  1143,  1144,  1148,  1153,  1155,  1161,
    1170,  1160,  1184,  1193,  1183,  1209,  1210,  1216,  1218,  1223,
    1225,  1227,  1234,  1236,  1245,  1250,  1255,  1257,  1259,  1266,
    1268,  1275,  1280,  1282,  1284,  1289,  1291,  1298,  1300,  1304,
    1306,  1311,  1313,  1318,  1320,  1326,  1325,  1331,  1335,  1338,
    1337,  1341,  1345,  1348,  1347,  1354,  1353,  1359,  1363,  1365,
    1368,  1370,  1376,  1378,  1384,  1385,  1387,  1402,  1408,  1431,
    1437,  1442,  1444,  1450,  1451,  1456,  1459,  1463,  1474,  1475,
    1480,  1486,  1488,  1493,  1495,  1501,  1502,  1506,  1508,  1514,
    1515,  1520,  1523,  1525,  1527,  1529,  1531,  1533,  1535,  1537,
    1541,  1550,  1558,  1559,  1561,  1565,  1571,  1573,  1576,  1580,
    1590,  1592,  1598,  1599,  1603,  1617,  1619,  1622,  1624,  1626,
    1634,  1642,  1654,  1658,  1662,  1677,  1676,  1689,  1693,  1697,
    1702,  1707,  1712,  1714,  1720,  1722,  1723,  1741,  1740,  1748,
    1760,  1763,  1773,  1762,  1783,  1791,  1796,  1808,  1811,  1794,
    1842,  1849,  1852,  1840,  1880,  1879,  1893,  1898,  1903,  1907,
    1911,  1922,  1929,  1936,  1943,  1954,  1960,  1964,  1970,  1969,
    2025,  2056,  2087,  2102,  2118,  2120,  2126,  2127,  2133,  2134,
    2138,  2139,  2144,  2149,  2151,  2158,  2158,  2168,  2170,  2169,
    2179,  2186,  2187,  2197,  2199,  2204,  2206,  2213,  2222,  2231,
    2240,  2250,  2265,  2265,  2275,  2276,  2286,  2288,  2294,  2296,
    2301
};
#endif

#if YYDEBUG || YYERROR_VERBOSE
/* YYTNME[SYMBOL-NUM] -- String name of the symbol SYMBOL-NUM.
   First, the terminals, then, starting at YYNTOKENS, nonterminals. */
static const char *const yytname[] =
{
  "$end", "error", "$undefined", "IDENTIFIER", "TYPENAME", "SCSPEC",
  "TYPESPEC", "TYPE_QUAL", "CONSTANT", "STRING", "ELLIPSIS", "SIZEOF",
  "ENUM", "STRUCT", "UNION", "IF", "ELSE", "WHILE", "DO", "FOR", "SWITCH",
  "CASE", "DEFAULT", "BREAK", "CONTINUE", "RETURN", "GOTO", "ASM_KEYWORD",
  "TYPEOF", "ALIGNOF", "ATTRIBUTE", "EXTENSION", "LABEL", "REALPART",
  "IMAGPART", "'='", "ASSIGN", "'?'", "':'", "OROR", "ANDAND", "'|'",
  "'^'", "'&'", "EQCOMPARE", "ARITHCOMPARE", "RSHIFT", "LSHIFT", "'+'",
  "'-'", "'*'", "'/'", "'%'", "MINUSMINUS", "PLUSPLUS", "UNARY",
  "HYPERUNARY", "'.'", "'('", "'['", "POINTSAT", "INTERFACE",
  "IMPLEMENTATION", "END", "SELECTOR", "DEFS", "ENCODE", "CLASSNAME",
  "PUBLIC", "PRIVATE", "PROTECTED", "PROTOCOL", "OBJECTNAME", "CLASS",
  "ALIAS", "OBJC_STRING", "')'", "';'", "'}'", "'~'", "'!'", "','", "'{'",
  "']'", "$accept", "program", "extdefs", "@1", "@2", "extdef", "datadef",
  "fndef", "@3", "@4", "@5", "@6", "@7", "@8", "identifier", "unop",
  "expr", "exprlist", "nonnull_exprlist", "unary_expr", "sizeof",
  "alignof", "cast_expr", "@9", "expr_no_commas", "@10", "@11", "@12",
  "@13", "@14", "primary", "@15", "string", "old_style_parm_decls",
  "lineno_datadecl", "datadecls", "datadecl", "lineno_decl", "decls",
  "setspecs", "setattrs", "decl", "typed_declspecs", "reserved_declspecs",
  "typed_declspecs_no_prefix_attr", "reserved_declspecs_no_prefix_attr",
  "declmods", "declmods_no_prefix_attr", "typed_typespecs",
  "reserved_typespecquals", "typespec", "typespecqual_reserved",
  "initdecls", "notype_initdecls", "maybeasm", "initdcl", "@16",
  "notype_initdcl", "@17", "maybe_attribute", "attributes", "attribute",
  "attribute_list", "attrib", "any_word", "init", "@18",
  "initlist_maybe_comma", "initlist1", "initelt", "@19", "initval", "@20",
  "designator_list", "designator", "nested_function", "@21", "@22",
  "notype_nested_function", "@23", "@24", "declarator",
  "after_type_declarator", "parm_declarator", "notype_declarator",
  "struct_head", "union_head", "enum_head", "structsp", "@25", "@26",
  "@27", "@28", "maybecomma", "maybecomma_warn", "component_decl_list",
  "component_decl_list2", "component_decl", "components",
  "component_declarator", "enumlist", "enumerator", "typename", "absdcl",
  "nonempty_type_quals", "type_quals", "absdcl1", "stmts",
  "lineno_stmt_or_labels", "xstmts", "errstmt", "pushlevel",
  "maybe_label_decls", "label_decls", "label_decl", "compstmt_or_error",
  "compstmt_start", "compstmt", "simple_if", "if_prefix", "do_stmt_start",
  "@29", "save_filename", "save_lineno", "lineno_labeled_stmt",
  "lineno_stmt_or_label", "stmt_or_label", "stmt", "@30", "@31", "@32",
  "@33", "@34", "@35", "@36", "@37", "@38", "@39", "all_iter_stmt",
  "all_iter_stmt_simple", "@40", "label", "maybe_type_qual", "xexpr",
  "asm_operands", "nonnull_asm_operands", "asm_operand", "asm_clobbers",
  "parmlist", "@41", "parmlist_1", "@42", "parmlist_2", "parms", "parm",
  "parmlist_or_identifiers", "@43", "parmlist_or_identifiers_1",
  "identifiers", "identifiers_or_typenames", "extension", 0
};
#endif

# ifdef YYPRINT
/* YYTOKNUM[YYLEX-NUM] -- Internal token number corresponding to
   token YYLEX-NUM.  */
static const unsigned short int yytoknum[] =
{
       0,   256,   257,   258,   259,   260,   261,   262,   263,   264,
     265,   266,   267,   268,   269,   270,   271,   272,   273,   274,
     275,   276,   277,   278,   279,   280,   281,   282,   283,   284,
     285,   286,   287,   288,   289,    61,   290,    63,    58,   291,
     292,   124,    94,    38,   293,   294,   295,   296,    43,    45,
      42,    47,    37,   297,   298,   299,   300,    46,    40,    91,
     301,   302,   303,   304,   305,   306,   307,   308,   309,   310,
     311,   312,   313,   314,   315,   316,    41,    59,   125,   126,
      33,    44,   123,    93
};
# endif

/* YYR1[YYN] -- Symbol number of symbol that rule YYN derives.  */
static const unsigned char yyr1[] =
{
       0,    84,    85,    85,    87,    86,    88,    86,    89,    89,
      89,    89,    90,    90,    90,    90,    90,    90,    90,    90,
      92,    93,    91,    91,    94,    95,    91,    91,    96,    97,
      91,    91,    98,    98,    99,    99,    99,    99,    99,    99,
      99,   100,   101,   101,   102,   102,   103,   103,   103,   103,
     103,   103,   103,   103,   103,   103,   103,   104,   105,   106,
     106,   107,   106,   108,   108,   108,   108,   108,   108,   108,
     108,   108,   108,   108,   108,   108,   109,   108,   110,   108,
     111,   112,   108,   113,   108,   108,   108,   114,   114,   114,
     114,   114,   115,   114,   114,   114,   114,   114,   114,   114,
     116,   116,   117,   117,   117,   118,   119,   119,   119,   119,
     120,   120,   120,   120,   121,   122,   122,   122,   122,   123,
     124,   125,   125,   125,   125,   125,   125,   125,   126,   126,
     127,   127,   127,   127,   128,   128,   129,   129,   129,   130,
     130,   130,   130,   131,   131,   131,   131,   132,   132,   133,
     133,   134,   134,   134,   134,   134,   135,   135,   135,   136,
     136,   137,   137,   138,   138,   140,   139,   139,   142,   141,
     141,   143,   143,   144,   144,   145,   146,   146,   147,   147,
     147,   147,   147,   148,   148,   148,   148,   149,   150,   149,
     149,   151,   151,   152,   152,   153,   153,   154,   153,   153,
     156,   155,   155,   155,   157,   157,   158,   158,   158,   160,
     161,   159,   163,   164,   162,   165,   165,   166,   166,   166,
     166,   166,   166,   166,   167,   167,   167,   167,   167,   167,
     167,   168,   168,   168,   168,   168,   168,   168,   168,   169,
     169,   170,   170,   171,   171,   173,   172,   172,   172,   174,
     172,   172,   172,   175,   172,   176,   172,   172,   177,   177,
     178,   178,   179,   179,   180,   180,   180,   181,   181,   181,
     181,   181,   181,   182,   182,   183,   183,   183,   184,   184,
     184,   185,   185,   186,   186,   187,   187,   188,   188,   189,
     189,   190,   190,   190,   190,   190,   190,   190,   190,   190,
     190,   191,   192,   192,   192,   192,   193,   193,   194,   195,
     196,   196,   197,   197,   198,   199,   199,   200,   201,   201,
     201,   201,   202,   202,   203,   205,   204,   206,   207,   208,
     208,   209,   210,   210,   211,   211,   211,   212,   211,   211,
     211,   213,   214,   211,   211,   211,   215,   216,   217,   211,
     218,   219,   220,   211,   221,   211,   211,   211,   211,   211,
     211,   211,   211,   211,   211,   211,   211,   222,   224,   223,
     225,   225,   225,   225,   226,   226,   227,   227,   228,   228,
     229,   229,   230,   231,   231,   233,   232,   234,   235,   234,
     234,   236,   236,   236,   236,   237,   237,   238,   238,   238,
     238,   238,   240,   239,   241,   241,   242,   242,   243,   243,
     244
};

/* YYR2[YYN] -- Number of symbols composing right hand side of rule YYN.  */
static const unsigned char yyr2[] =
{
       0,     2,     0,     1,     0,     2,     0,     3,     1,     1,
       5,     2,     3,     4,     4,     2,     2,     2,     2,     1,
       0,     0,     7,     4,     0,     0,     7,     4,     0,     0,
       6,     3,     1,     1,     1,     1,     1,     1,     1,     1,
       1,     1,     0,     1,     1,     3,     1,     2,     2,     2,
       2,     2,     4,     2,     4,     2,     2,     1,     1,     1,
       4,     0,     7,     1,     3,     3,     3,     3,     3,     3,
       3,     3,     3,     3,     3,     3,     0,     4,     0,     4,
       0,     0,     7,     0,     5,     3,     3,     1,     1,     1,
       3,     3,     0,     4,     4,     4,     3,     3,     2,     2,
       1,     2,     0,     1,     2,     3,     1,     1,     2,     2,
       4,     4,     2,     2,     3,     1,     1,     2,     2,     0,
       0,     4,     4,     3,     3,     2,     2,     2,     2,     3,
       0,     2,     2,     2,     2,     3,     0,     2,     2,     1,
       1,     2,     2,     1,     1,     2,     2,     2,     3,     0,
       2,     1,     1,     1,     4,     4,     1,     1,     1,     1,
       3,     1,     3,     0,     4,     0,     6,     3,     0,     6,
       3,     0,     1,     1,     2,     6,     1,     3,     0,     1,
       4,     6,     4,     1,     1,     1,     1,     1,     0,     4,
       1,     0,     2,     1,     3,     3,     2,     0,     4,     1,
       0,     4,     1,     1,     1,     2,     2,     5,     3,     0,
       0,     5,     0,     0,     5,     1,     1,     3,     3,     4,
       3,     3,     3,     1,     3,     4,     4,     3,     3,     3,
       1,     3,     3,     3,     4,     4,     3,     3,     1,     1,
       2,     1,     2,     1,     2,     0,     7,     5,     2,     0,
       7,     5,     2,     0,     8,     0,     7,     2,     0,     1,
       0,     1,     1,     2,     0,     3,     2,     3,     1,     3,
       1,     1,     2,     1,     3,     4,     6,     5,     1,     3,
       1,     1,     3,     2,     2,     0,     1,     1,     2,     0,
       2,     3,     3,     2,     3,     4,     3,     2,     3,     2,
       3,     1,     1,     2,     2,     2,     0,     1,     2,     0,
       0,     1,     1,     2,     3,     1,     2,     1,     2,     6,
       5,     5,     2,     2,     4,     0,     4,     0,     0,     3,
       4,     3,     1,     1,     1,     1,     2,     0,     4,     1,
       3,     0,     0,     7,     5,     2,     0,     0,     0,    12,
       0,     0,     0,    12,     0,     6,     2,     2,     2,     3,
       6,     8,    10,    12,     3,     4,     1,     1,     0,     6,
       3,     5,     2,     3,     0,     1,     0,     1,     0,     1,
       1,     3,     4,     1,     3,     0,     2,     2,     0,     4,
       2,     0,     1,     1,     3,     1,     3,     4,     4,     4,
       4,     4,     0,     2,     1,     2,     1,     3,     1,     3,
       1
};

/* YYDEFACT[STATE-NAME] -- Default rule to reduce with in state
   STATE-NUM when YYTABLE doesn't specify something else to do.  Zero
   means the default is an error.  */
static const unsigned short int yydefact[] =
{
       4,     0,     6,     0,     1,     0,     0,   153,   144,   151,
     143,   243,   239,   241,     0,     0,     0,   410,    19,     5,
       9,     8,     0,   119,   119,   139,   130,   140,   173,     0,
       0,     0,   152,     0,     7,    17,    18,   244,   240,   242,
       0,     0,     0,   238,   289,     0,     0,   161,   120,     0,
      16,     0,    15,     0,   141,   130,   142,   146,   145,   128,
     174,    32,    33,   264,   248,   264,   252,   255,   257,    11,
      87,    88,   100,    57,    58,     0,     0,     0,    34,    36,
      35,     0,    38,    37,     0,    39,    40,     0,     0,    41,
      59,     0,     0,    63,    44,    46,    89,     0,   287,     0,
     285,   149,     0,   285,   178,     0,     0,    12,     0,     0,
      31,     0,   402,     0,     0,   171,   223,   289,     0,     0,
     159,   120,     0,   215,   216,     0,     0,   129,   132,   156,
     157,   131,   133,   158,     0,     0,   245,     0,   249,     0,
     253,    55,    56,    50,    47,     0,     0,     0,     0,    49,
       0,     0,     0,    51,     0,    53,     0,     0,    80,    78,
      76,     0,     0,     0,     0,     0,     0,     0,     0,     0,
       0,     0,     0,    99,    98,     0,    42,     0,     0,   101,
      48,   154,   289,   385,     0,   120,   283,   286,   147,   155,
     288,   149,   284,   184,   185,   186,   183,     0,   176,   179,
     290,   233,   232,   162,   163,   237,     0,   231,     0,     0,
     236,     0,     0,    29,     0,   327,   107,   328,   170,   172,
       0,     0,    14,     0,     0,    23,     0,   171,   402,     0,
      13,    27,     0,   171,   271,   266,   119,   263,   119,     0,
     264,   171,   264,   280,   281,   260,   278,     0,    91,    90,
     317,   309,     0,     0,    10,    45,     0,     0,    85,    86,
       0,     0,     0,     0,    74,    75,    73,    72,    71,    70,
      69,    64,    65,    66,    67,    68,    96,     0,    43,     0,
      97,   293,     0,   297,     0,   299,     0,     0,   385,     0,
     150,   148,     0,   178,    42,     0,     0,   406,   392,   119,
     119,   404,     0,   393,   395,   403,     0,   234,   235,   308,
       0,   109,   104,   108,     0,   168,   221,   217,   160,   222,
      21,   167,   218,   220,     0,    25,   247,   327,   265,   327,
     272,     0,   251,     0,     0,   261,     0,   260,   318,   310,
      93,    61,    60,    52,    54,     0,     0,    79,    77,    94,
      95,   292,   291,   386,   298,   300,   294,   296,     0,   175,
     177,    87,     0,   164,   390,   285,   285,   387,   388,     0,
     405,     0,     0,    30,   315,   105,   119,   119,   136,     0,
       0,   165,   219,     0,   267,   273,   328,   269,   171,   171,
     282,   279,   171,     0,     0,     0,   311,   312,     0,    81,
      84,   295,   180,     0,   182,   230,   289,   385,   120,   171,
     171,   171,   289,   120,   171,   171,     0,   394,   396,   407,
     316,   112,     0,   113,     0,   136,   134,   190,   188,   187,
     169,    22,     0,    26,   327,     0,   246,   250,   256,   171,
     408,     0,     0,     0,   327,     0,     0,   116,   328,   302,
     313,   203,    87,     0,     0,   200,     0,   202,     0,   258,
     193,   199,     0,     0,     0,     0,   293,     0,   402,     0,
     397,   398,   399,   293,     0,   400,   401,   389,     0,     0,
     163,   135,   138,   137,     0,   166,   274,     0,   171,   254,
     314,     0,   320,   118,   117,   307,     0,   321,   305,   304,
     303,     0,   206,     0,     0,   197,    62,     0,   192,     0,
     205,   196,    82,   181,   228,   229,   224,     0,   227,     0,
     110,   111,     0,   171,     0,   275,   409,   319,   153,     0,
     341,   325,     0,     0,     0,     0,     0,     0,     0,     0,
     374,   366,     0,     0,   114,   119,   119,   334,   339,     0,
       0,   331,   332,   335,   367,   333,     0,     0,   208,     0,
       0,   194,   195,   225,   226,   189,   277,   171,     0,     0,
     327,   309,     0,     0,   372,   356,   357,   358,     0,     0,
       0,   375,     0,   171,   336,   125,     0,   126,     0,     0,
     323,   328,   322,   345,     0,   127,     0,   201,   198,   276,
       0,     0,     0,   377,    46,   327,     0,     0,     0,   370,
     359,     0,   364,     0,   373,     0,   123,   209,     0,   124,
     212,   340,   327,     0,     0,   207,   324,     0,   326,   368,
     350,   328,   346,   354,     0,   365,     0,   121,     0,   122,
       0,   338,   329,   327,     0,   342,   327,   376,     0,   376,
     327,   371,   378,     0,   210,   213,   330,   344,   327,   369,
       0,     0,     0,   355,     0,     0,   379,   380,   360,     0,
       0,   343,   351,   347,     0,   378,     0,     0,   211,   214,
     376,   376,     0,     0,   361,   381,     0,     0,   382,     0,
       0,   352,   348,   383,     0,   362,   327,   327,     0,     0,
     353,   349,   363,   384
};

/* YYDEFGOTO[NTERM-NUM]. */
static const short int yydefgoto[] =
{
      -1,     1,     2,     3,     5,    19,    20,    21,   226,   380,
     232,   383,   114,   310,   456,    87,   603,   277,    89,    90,
      91,    92,    93,   398,    94,   263,   262,   260,   464,   261,
      95,   147,    96,   213,   214,   215,   375,   443,   444,    22,
     109,   544,   299,    59,   376,   426,   300,    25,   100,   188,
      26,   131,   119,    46,   115,   120,   432,    47,   379,   218,
     219,    28,   197,   198,   199,   430,   484,   458,   459,   460,
     560,   461,   504,   462,   463,   616,   638,   669,   619,   640,
     670,   204,   123,   409,   124,    29,    30,    31,    32,   240,
     242,   247,   139,   508,   336,   134,   135,   237,   384,   385,
     245,   246,   102,   186,   103,   105,   187,   445,   446,   496,
     216,   339,   395,   396,   397,   373,   251,   374,   548,   549,
     550,   570,   591,   314,   592,   449,   551,   552,   622,   569,
     658,   649,   681,   697,   647,   680,   696,   650,   553,   554,
     646,   555,   582,   606,   665,   666,   667,   694,   283,   284,
     301,   416,   302,   303,   304,   207,   208,   305,   306,   441,
      97
};

/* YYPACT[STATE-NUM] -- Index in YYTABLE of the portion describing
   STATE-NUM.  */
#define YYPACT_NINF -510
static const short int yypact[] =
{
      96,   110,   113,  2397,  -510,  2397,   221,  -510,  -510,  -510,
    -510,    93,    93,    93,    78,    86,   137,  -510,  -510,  -510,
    -510,  -510,   169,    77,   371,   170,  -510,    93,  -510,    84,
      89,    91,  -510,  2397,  -510,  -510,  -510,    93,    93,    93,
    2242,  2124,   148,  -510,  -510,   169,    -4,  -510,    93,  1382,
    -510,   310,  -510,   169,   170,  -510,    93,  -510,  -510,   563,
    -510,  -510,  -510,  -510,   134,  -510,   147,  -510,   150,  -510,
    -510,  -510,  -510,  -510,  -510,  2242,  2242,   304,  -510,  -510,
    -510,  2242,  -510,  -510,  1145,  -510,  -510,  2242,   172,   174,
    -510,  2275,  2308,  -510,  2485,   851,   248,  2242,  -510,   193,
     291,  -510,   216,   614,   349,   246,   187,  -510,   310,   169,
    -510,   243,  -510,  1484,   480,    93,  -510,  -510,   310,    62,
    -510,    93,  1477,   273,   300,   239,  1444,   563,  -510,  -510,
    -510,  -510,    93,  -510,   232,   988,  -510,   286,  -510,   472,
    -510,  -510,  -510,  -510,  -510,   250,   294,   318,   297,  -510,
     315,  2242,  1145,  -510,  1145,  -510,  2242,  2242,   372,  -510,
    -510,  2242,  2242,  2242,  2242,  2242,  2242,  2242,  2242,  2242,
    2242,  2242,  2242,  -510,  -510,   304,  2242,  2242,   304,  -510,
    -510,  -510,  -510,   291,  1537,    93,  -510,   379,   422,  -510,
    -510,  -510,  -510,  -510,  -510,  -510,  -510,   103,  -510,   354,
    -510,   300,  -510,  -510,   395,   300,   416,  -510,  1599,  1590,
    -510,   350,   364,  -510,   323,    64,  -510,  -510,   408,    93,
     610,   206,  -510,   310,   310,  -510,   480,    93,  -510,  1643,
    -510,  -510,   480,    93,  -510,  -510,   435,   369,   197,  1654,
    -510,    93,  -510,  -510,   427,   385,  -510,   472,  -510,  -510,
    -510,   399,   407,  2015,  -510,  2485,   415,   425,  2485,  2485,
    2242,   466,  2242,  2242,  2097,  2389,  2494,   484,  1226,   540,
     540,   292,   292,  -510,  -510,  -510,  -510,   431,   174,   437,
    -510,   201,   230,  -510,   819,  -510,   439,   291,  -510,  1696,
    -510,   422,   434,   349,  2341,    58,   438,  -510,  -510,  -510,
    1757,  -510,   449,   242,  -510,  -510,   111,  -510,  -510,  -510,
      69,  -510,  -510,  -510,   911,  -510,   273,  -510,  -510,   273,
    -510,   492,  -510,  -510,   457,  -510,  -510,  -510,  -510,  -510,
    -510,   464,  -510,   481,  2242,   304,   493,   385,  -510,   512,
    -510,  -510,  -510,  -510,  -510,   534,  2242,  1987,  2213,  -510,
    -510,   379,  -510,  -510,  -510,   379,  -510,  -510,   490,  -510,
    -510,   115,   505,  -510,  -510,   368,   344,  -510,  -510,  1704,
    -510,   581,   318,  -510,  -510,  -510,   517,   734,  -510,  1319,
      69,  -510,  -510,    69,   514,  -510,  -510,   514,    93,    93,
    2485,  -510,    93,   519,   304,   929,   512,  -510,   760,  -510,
    1775,  -510,  -510,  2242,  -510,  -510,  -510,   344,    93,   164,
     208,    93,  -510,    93,   208,    93,   819,  -510,  -510,  -510,
    -510,  -510,   310,  -510,   169,  -510,   402,  -510,  -510,  2485,
    -510,  -510,  1319,  -510,  -510,  1018,  -510,  -510,  -510,    93,
    -510,   284,   441,   676,   520,   524,   849,  -510,  -510,  -510,
    -510,  -510,   565,   304,  2242,  -510,   568,  2485,   530,   528,
    -510,  -510,   226,  1260,  2242,   131,   465,   368,  -510,  1749,
    -510,  -510,  -510,   557,   344,  -510,  -510,  -510,   309,   314,
      63,   402,  -510,  -510,   760,  -510,  -510,  2242,    42,  -510,
    -510,   304,  -510,  -510,  -510,  -510,   541,  -510,  -510,  -510,
    -510,  1883,  -510,  2421,   760,  -510,  -510,  1201,  -510,  1373,
    -510,  -510,  1775,  -510,   421,   421,  -510,  1802,  -510,   529,
    -510,  -510,   545,  2466,  2242,  -510,  -510,  -510,   586,   567,
    -510,  -510,   572,   575,  2242,   601,   564,   566,  2157,    95,
     641,  -510,   613,   576,  -510,   579,   774,  -510,   636,  1009,
      43,  -510,  -510,  -510,  -510,  -510,  2071,  2242,  -510,   577,
    1373,  -510,  -510,  -510,  -510,  -510,  -510,  2466,  2242,   599,
    -510,  2190,  2242,  1827,  -510,  -510,  -510,  -510,   584,  2242,
     588,  -510,   608,    93,  -510,  -510,   310,  -510,   169,  1089,
    -510,  -510,  -510,  -510,  2242,  -510,  2440,  -510,  -510,  -510,
     593,  2242,   653,  -510,   578,  -510,   594,   598,  2242,  -510,
    -510,   615,  -510,  2242,  -510,   316,  -510,   163,   343,  -510,
    1044,  -510,  -510,  1963,   600,  -510,  -510,   632,  -510,  -510,
    -510,  -510,  -510,  -510,  1907,  -510,    40,  -510,   480,  -510,
     480,  -510,  -510,  -510,   634,  -510,  -510,  2242,  1209,  2242,
    -510,  -510,   666,   635,  -510,  -510,  -510,  -510,  -510,  -510,
     637,  1209,   638,  -510,   659,    41,   640,  -510,  -510,   318,
     318,  -510,  -510,  -510,  2242,   666,   645,   666,  -510,  -510,
    2242,  2242,   642,    44,  -510,  -510,   647,   651,  -510,   416,
     654,  -510,  -510,   248,   219,  -510,  -510,  -510,   655,   416,
    -510,  -510,  -510,   248
};

/* YYPGOTO[NTERM-NUM].  */
static const short int yypgoto[] =
{
    -510,  -510,  -510,  -510,  -510,   109,  -510,  -510,  -510,  -510,
    -510,  -510,  -510,  -510,   -13,  -510,   -27,   442,  -147,   447,
    -510,  -510,   -35,  -510,   288,  -510,  -510,  -510,  -510,  -510,
     157,  -510,  -183,  -173,   518,  -510,  -510,  -375,  -510,     3,
     -96,  -509,     1,   680,  -510,   312,     2,    -9,   -75,   552,
      34,  -156,  -386,   -42,  -100,   -65,  -510,  -510,  -510,   190,
      -3,    92,  -510,   451,  -510,   313,  -510,  -401,  -510,   252,
    -510,  -397,  -510,  -510,   287,  -510,  -510,  -510,  -510,  -510,
    -510,   -39,   -64,    99,    23,  -510,  -510,  -510,   -20,  -510,
    -510,  -510,  -510,  -510,   413,   -14,  -510,   521,   436,   332,
     523,   432,    24,   -79,   -72,   -97,  -128,   330,  -510,  -510,
    -153,   205,  -510,  -510,   381,  -299,  -510,  -114,  -510,  -510,
    -510,  -510,   -77,  -337,  -461,   336,  -510,   160,  -510,  -510,
    -510,  -510,  -510,  -510,  -510,  -510,  -510,  -510,  -510,  -510,
    -510,   161,  -510,  -466,   121,  -510,   108,  -510,   502,  -510,
    -246,  -510,  -510,  -510,   429,  -200,  -510,  -510,  -510,  -510,
      -2
};

/* YYTABLE[YYPACT[STATE-NUM]].  What to do in state STATE-NUM.  If
   positive, shift that token.  If negative, reduce the rule which
   number is the opposite.  If zero, do what YYDEFACT says.
   If YYTABLE_NINF, syntax error.  */
#define YYTABLE_NINF -392
static const short int yytable[] =
{
      27,    33,    27,    33,    23,    24,    23,    24,    37,    38,
      39,   125,   122,    88,    99,    54,    64,    66,    68,    48,
     220,    56,   227,   295,   192,   224,    51,    53,   322,   278,
      27,    33,   290,   252,    23,    24,   478,   217,   353,   133,
     141,   142,    48,   203,   593,    49,   144,   595,   121,   435,
      48,   137,   149,   320,   221,   282,   132,   146,    55,   325,
     236,   311,   180,   238,   143,  -103,   511,   179,   106,   494,
     372,   498,    16,   107,   312,   101,   126,   108,   652,   675,
     524,   431,   689,   522,   433,   281,   211,    61,    62,   287,
     111,   196,    61,    62,    61,    62,    -2,   185,    61,    62,
     185,   594,    48,   559,   227,   121,    48,   133,   148,   602,
       4,   501,   562,    -3,    34,   121,   653,   676,   101,    60,
     690,   112,   113,    16,   132,   146,   244,   146,   201,    60,
      60,    60,   205,   239,   363,   290,    40,   191,   217,   222,
      60,   106,    69,   223,    41,   579,  -103,   278,    60,   217,
     279,   250,   595,   351,    50,   217,   316,   286,   318,   355,
     319,   641,   276,   598,   236,   280,    63,   238,   133,   101,
     477,    65,    43,    67,   144,    57,   256,    58,   257,   292,
     185,   660,   656,   662,   293,   659,   101,   370,   101,   663,
     111,   402,   371,  -163,    16,    42,   403,   671,  -163,    16,
     615,     7,   324,     9,   190,    27,   104,   513,   200,    11,
      12,    13,   151,    60,   686,   687,   136,   121,   342,    44,
     121,   121,   468,   469,    60,    15,   331,    45,   333,   138,
     630,    16,   140,   345,   244,   700,   701,   239,    16,   327,
    -163,   329,   447,   201,  -163,   112,   113,   205,   150,    43,
     386,   182,   386,   200,   623,   151,   465,   179,   420,   183,
     184,   509,   358,   202,   228,   229,   112,   113,   516,   181,
     483,   133,   191,   101,  -270,  -270,    16,    60,   185,   282,
     196,    27,   317,   453,   185,   454,   411,   415,   288,   289,
     493,    54,   189,   499,   648,   698,    44,    56,    35,    36,
     699,   206,   365,   366,    45,   377,   352,    61,    62,   466,
     233,    60,   467,    43,   116,   473,   230,   474,   448,   368,
     108,    16,   244,   369,   212,   483,   248,  -106,  -106,  -106,
    -106,   228,   229,  -106,    55,  -106,  -106,  -106,   351,   355,
      16,   182,   170,   171,   172,   351,   355,    43,   378,   183,
     184,  -106,    61,    62,   193,   194,   195,   386,   112,   113,
     117,   490,   408,   413,   241,   491,    27,   448,   118,   448,
     249,    43,   405,   253,    16,     7,     8,     9,    10,   422,
     424,   440,   479,    11,    12,    13,   520,   547,   410,   414,
     223,   521,   254,   637,   412,   108,   488,   223,    16,    15,
     250,    16,   407,   184,   413,  -106,   133,   482,   129,   130,
     -83,   425,   294,    27,    11,    12,    13,   321,   406,   121,
     639,    48,   111,   326,   108,    72,   407,   184,   129,   130,
     106,   332,   121,   308,    11,    12,    13,   288,   289,   255,
     502,   309,   519,   315,   258,   259,   328,   480,    52,   264,
     265,   266,   267,   268,   269,   270,   271,   272,   273,   274,
     275,   133,   334,   408,   408,   654,   335,   655,    43,   405,
     413,   413,   200,   243,   543,    61,    62,   338,   526,   468,
     469,   212,   144,   340,  -327,  -327,  -327,  -327,   542,   201,
     205,   343,  -327,  -327,  -327,    16,   201,   205,    27,   556,
      60,   344,   545,   546,   346,    60,   693,   349,  -327,   547,
     359,   578,  -268,  -268,   364,   406,   703,   227,   309,   492,
     350,   180,   354,   407,   184,   367,   580,   381,   631,   165,
     166,   167,   168,   169,   170,   171,   172,    54,   153,   155,
     382,   600,   388,    56,   394,   607,   618,   617,   586,   588,
     347,   348,   611,    27,   556,   678,   679,   545,   546,   389,
      43,   217,  -102,   217,   200,   514,   515,   624,   128,   129,
     130,   392,   399,   401,   627,    11,    12,    13,   436,   437,
      55,   404,   438,   121,   419,    48,   636,    16,   168,   169,
     170,   171,   172,    16,   421,   434,   543,   439,  -306,   470,
     471,   472,   497,   -32,   475,   476,   505,   412,   506,   507,
     542,   620,   564,    43,   116,   407,   184,   200,     7,   527,
       9,   190,   390,   565,   -33,   568,    11,    12,    13,   489,
     571,   173,   174,   572,   400,   175,   176,   177,   178,   574,
      16,   575,    15,   576,    16,    27,   661,   682,   581,   545,
     546,   583,   589,   584,   629,   597,   585,   601,    27,   661,
     117,   610,   545,   546,   182,   612,   613,   429,   118,   626,
     628,   632,   183,   184,   633,   664,   644,   212,   525,  -115,
    -115,  -115,  -115,  -115,  -115,  -115,   457,  -115,  -115,  -115,
    -115,  -115,   635,  -115,  -115,  -115,  -115,  -115,  -115,  -115,
    -115,  -115,  -115,  -115,  -115,  -115,  -115,  -115,   645,  -115,
    -115,   657,   668,   566,   672,   673,  -115,   674,   688,  -115,
     429,   677,   684,   691,  -115,  -115,  -115,   692,   604,  -115,
    -115,   695,   702,   313,  -115,   127,   362,   481,     7,    57,
       9,    58,   503,   291,   360,   485,    11,    12,    13,   510,
     393,   457,   512,  -115,  -115,  -115,  -115,   599,  -115,   561,
     330,   451,    15,   452,    62,   387,   486,   391,    71,    72,
     337,    73,   457,   614,   495,   523,   605,   450,     7,     8,
       9,    10,   500,   642,   643,   685,    11,    12,    13,    74,
     356,    17,   457,    75,    76,   457,   683,   457,   418,     0,
      77,     0,    15,    78,    16,     0,     0,     0,    79,    80,
      81,   423,   567,    82,    83,     0,     0,   453,    84,   454,
     296,     0,   573,     7,     8,     9,    10,     0,     0,   298,
       0,    11,    12,    13,     0,     0,     0,     0,  -191,    85,
      86,     0,   455,     0,     0,   596,     0,    15,   457,    16,
     212,   587,  -327,  -327,  -327,  -327,  -327,  -327,  -327,     0,
    -327,  -327,  -327,  -327,  -327,     0,  -327,  -327,  -327,  -327,
    -327,  -327,  -327,  -327,  -327,  -327,  -327,  -327,  -327,  -327,
    -327,     0,  -327,  -327,     0,     0,     0,     0,     0,  -327,
       0,     0,  -327,     0,     0,  -391,   634,  -327,  -327,  -327,
       0,     0,  -327,  -327,   173,   174,     0,  -327,   175,   176,
     177,   178,     0,     0,     0,     7,     8,     9,    10,     0,
       0,     0,     0,    11,    12,    13,  -327,  -301,  -327,  -327,
     442,  -327,  -327,  -327,  -327,  -327,  -327,  -327,  -327,    15,
    -327,  -327,  -327,  -327,  -327,     0,  -327,  -327,  -327,  -327,
    -327,  -327,  -327,  -327,  -327,  -327,  -327,  -327,  -327,  -327,
    -327,     0,  -327,  -327,     0,     0,     0,     0,     0,  -327,
       0,     0,  -327,     0,     0,     0,     0,  -327,  -327,  -327,
       0,     0,  -327,  -327,     0,     0,     0,  -327,     0,   234,
       0,     0,     7,     0,     9,    98,     0,     0,     0,     0,
      11,    12,    13,     0,     0,     0,  -327,     0,  -327,  -327,
     590,  -327,  -327,  -327,     0,     0,    15,  -327,  -327,    17,
    -327,    43,   116,     0,  -327,     0,  -327,  -327,  -327,  -327,
    -327,  -327,  -327,  -327,  -327,  -327,  -327,     0,  -327,     0,
    -327,     0,  -327,  -327,     0,     0,     0,     0,    16,  -327,
       0,     0,  -327,     0,     0,     0,   487,  -327,  -327,  -327,
       0,     0,  -327,  -327,     0,   235,  -262,  -327,   117,     0,
       0,   111,     0,     0,  -163,     0,   118,     0,     0,  -163,
       0,     0,     0,     0,     0,     0,  -327,     0,  -327,  -327,
     621,  -327,  -337,  -337,     0,     0,     0,  -337,  -337,     0,
    -337,     0,   112,   113,  -337,     0,  -337,  -337,  -337,  -337,
    -337,  -337,  -337,  -337,  -337,  -337,  -337,     0,  -337,     0,
    -337,  -163,  -337,  -337,     0,  -163,     0,     0,     0,  -337,
       0,     0,  -337,     0,     0,     0,     0,  -337,  -337,  -337,
       0,     0,  -337,  -337,     0,     0,   145,  -337,    70,     7,
       0,     9,    98,    71,    72,     0,    73,    11,    12,    13,
       0,     0,     0,     0,     0,     0,  -337,     0,  -337,  -337,
       0,  -337,     0,    15,    74,     0,    17,     0,    75,    76,
       0,     0,     0,     0,     0,    77,     0,     0,    78,     0,
       0,     0,     0,    79,    80,    81,     0,     0,    82,    83,
       0,     0,   451,    84,   452,    62,     0,     0,     0,    71,
      72,     0,    73,     7,     8,     9,    10,     0,     0,     0,
       0,    11,    12,    13,    85,    86,     0,   -92,     0,     0,
      74,     0,    17,     0,    75,    76,     0,    15,     0,    16,
      17,    77,     0,     0,    78,     0,     0,     0,     0,    79,
      80,    81,     0,     0,    82,    83,     0,     0,   453,    84,
     454,   451,     0,    70,     0,     0,     0,     0,    71,    72,
       0,    73,   166,   167,   168,   169,   170,   171,   172,  -259,
      85,    86,     0,   455,     0,     0,     0,     0,     0,    74,
       0,    17,     0,    75,    76,  -204,     0,     0,     0,     0,
      77,     0,     0,    78,     0,     0,     0,     0,    79,    80,
      81,     0,     0,    82,    83,     0,     0,  -204,    84,  -204,
     427,     0,    70,     0,     0,     0,     0,    71,    72,     0,
      73,     0,     0,     0,     0,     0,     0,     0,     0,    85,
      86,     0,   455,     0,     0,     0,     0,     0,    74,     0,
      17,     0,    75,    76,     0,     0,     0,     0,     0,    77,
       0,     0,    78,     0,     0,     0,     0,    79,    80,    81,
       0,     0,    82,    83,   451,     0,    70,    84,     0,     0,
       0,    71,    72,   110,    73,     0,   -28,   -28,   -28,   -28,
       0,     0,     0,     0,   -28,   -28,   -28,     0,    85,    86,
       0,   428,    74,     0,    17,     0,    75,    76,     0,   111,
     -28,     0,  -163,    77,     0,     0,    78,  -163,     0,     0,
       0,    79,    80,    81,     0,     0,    82,    83,     0,     0,
       0,    84,     0,     0,     0,     0,     0,     0,     0,     0,
     112,   113,     0,     0,     0,   231,     0,     0,   -24,   -24,
     -24,   -24,    85,    86,     0,   455,   -24,   -24,   -24,  -163,
       0,     0,     0,  -163,   -28,     0,     0,     0,     0,     0,
       0,   111,   -24,     0,  -163,     0,     0,     0,   225,  -163,
       0,   -20,   -20,   -20,   -20,     0,     0,    70,     0,   -20,
     -20,   -20,    71,    72,     0,    73,     0,     0,     0,     0,
       0,     0,   112,   113,   111,   -20,     0,  -163,     0,     0,
       0,     0,  -163,    74,     0,    17,     0,    75,    76,     0,
       0,  -163,     0,     0,    77,  -163,   -24,    78,     0,     0,
       0,     0,    79,    80,   209,     0,     0,    82,    83,     0,
      70,     0,    84,     0,     0,    71,    72,     0,    73,     0,
       0,     0,     0,     0,  -163,     0,     0,     0,  -163,   -20,
       0,     0,     0,    85,    86,     0,    74,   210,    17,     0,
      75,    76,     0,     0,     0,     0,     0,    77,     0,     0,
      78,     0,     0,     0,     0,    79,    80,    81,     0,     0,
      82,    83,     0,    70,     0,    84,     0,     0,    71,    72,
     296,    73,   297,     7,     8,     9,    10,     0,     0,   298,
       0,    11,    12,    13,     0,     0,    85,    86,     0,    74,
     285,    17,     0,    75,    76,     0,     0,    15,     0,    16,
      77,     0,     0,    78,     0,     0,     0,     0,    79,    80,
      81,     0,     0,    82,    83,     0,    70,     0,    84,     0,
       0,    71,    72,     0,    73,   234,     0,     0,     7,     0,
       9,    98,     0,     0,     0,     0,    11,    12,    13,    85,
      86,     0,    74,   307,    17,  -391,    75,    76,     0,     0,
       0,     0,    15,    77,     0,    17,    78,     0,     0,     0,
       0,    79,    80,    81,     0,     0,    82,    83,     0,    70,
       0,    84,     0,     0,    71,    72,     0,    73,     7,     8,
       9,    10,     0,     0,   417,     0,    11,    12,    13,     0,
       0,     0,    85,    86,     0,    74,   323,    17,     0,    75,
      76,     0,    15,     0,    16,     0,    77,     0,     0,    78,
       0,     0,     0,     0,    79,    80,    81,     0,     0,    82,
      83,     0,    70,     0,    84,     0,     0,    71,    72,     0,
      73,     7,     8,     9,    10,     0,     0,     0,     0,    11,
      12,    13,     0,     0,     0,    85,    86,     0,    74,   357,
      17,     0,    75,    76,     0,    15,     0,    16,     0,    77,
       0,     0,    78,     0,     0,     0,     0,    79,    80,   517,
       0,     0,    82,    83,     0,    70,     0,    84,     0,     0,
      71,    72,   158,    73,   159,   160,   161,   162,   163,   164,
     165,   166,   167,   168,   169,   170,   171,   172,    85,    86,
       0,    74,   518,    17,     0,    75,    76,   608,     0,     0,
       0,     0,    77,     0,     0,    78,     0,     0,     0,     0,
      79,    80,    81,     0,     0,    82,    83,     0,     0,     0,
      84,     0,   156,   157,   158,   609,   159,   160,   161,   162,
     163,   164,   165,   166,   167,   168,   169,   170,   171,   172,
       0,    85,    86,     0,     0,   563,   452,   528,     8,     9,
      10,    71,    72,     0,    73,    11,    12,    13,   529,     0,
     530,   531,   532,   533,   534,   535,   536,   537,   538,   539,
     540,    15,    74,    16,    17,     0,    75,    76,     0,     0,
       0,     0,     0,    77,     0,     0,    78,     0,     0,     0,
       0,    79,    80,    81,     0,     0,    82,    83,     0,     0,
       0,    84,   156,   157,   158,   651,   159,   160,   161,   162,
     163,   164,   165,   166,   167,   168,   169,   170,   171,   172,
     541,     0,    85,    86,     0,   250,   452,    62,     0,     0,
       0,    71,    72,     0,    73,     0,     0,     0,   529,     0,
     530,   531,   532,   533,   534,   535,   536,   537,   538,   539,
     540,     0,    74,     0,    17,     0,    75,    76,     0,     0,
       0,     0,     0,    77,     0,     0,    78,     0,     0,     0,
       0,    79,    80,    81,     0,     0,    82,    83,    70,     0,
       0,    84,     0,    71,    72,     0,    73,   160,   161,   162,
     163,   164,   165,   166,   167,   168,   169,   170,   171,   172,
     541,     0,    85,    86,    74,   250,    17,     0,    75,    76,
       0,     0,     0,     0,     0,    77,     0,     0,    78,     0,
       0,     0,     0,    79,    80,    81,     0,     0,    82,    83,
       0,     0,     0,    84,    70,     7,     8,     9,    10,    71,
      72,     0,    73,    11,    12,    13,     0,     0,     0,     0,
       0,     0,     0,     0,    85,    86,     0,   341,     0,    15,
      74,    16,    17,     0,    75,    76,     0,     0,     0,     0,
       0,    77,     0,     0,    78,     0,     0,     0,     0,    79,
      80,    81,     0,     0,    82,    83,     0,    70,     7,    84,
       9,    98,    71,    72,     0,    73,    11,    12,    13,   162,
     163,   164,   165,   166,   167,   168,   169,   170,   171,   172,
      85,    86,    15,    74,     0,    17,     0,    75,    76,     0,
      70,     0,     0,     0,    77,    71,    72,    78,    73,     0,
       0,     0,    79,    80,    81,     0,     0,    82,    83,     0,
       0,     0,    84,     0,     0,     0,    74,     0,    17,     0,
      75,    76,     0,    70,     0,     0,     0,    77,    71,    72,
      78,    73,     0,    85,    86,    79,    80,    81,     0,     0,
      82,    83,     0,     0,     0,    84,     0,     0,     0,    74,
       0,    17,     0,    75,    76,     0,     0,     0,     0,     0,
      77,     0,     0,    78,   577,     0,    85,    86,    79,    80,
      81,     0,     0,    82,    83,    70,     0,     0,    84,     0,
      71,    72,     0,    73,   161,   162,   163,   164,   165,   166,
     167,   168,   169,   170,   171,   172,     0,  -376,     0,    85,
      86,    74,     0,    17,     0,    75,    76,     0,    70,     0,
       0,     0,    77,    71,    72,    78,    73,     0,     0,     0,
      79,    80,    81,     0,     0,    82,    83,     0,     0,     0,
      84,     0,     0,     0,    74,     0,    17,     0,    75,    76,
       0,    70,     0,     0,     0,    77,    71,    72,    78,    73,
       0,    85,    86,    79,    80,    81,     0,     0,    82,    83,
       0,     0,     0,   152,     0,     0,     0,    74,     0,    17,
       0,    75,    76,     0,   361,     0,     0,     0,    77,    71,
      72,    78,    73,     0,    85,    86,    79,    80,    81,     0,
       0,    82,    83,     0,     0,     0,   154,     0,     0,     0,
      74,     0,    17,     0,    75,    76,     0,     0,     0,     0,
       0,    77,     0,     0,    78,     0,     0,    85,    86,    79,
      80,    81,     0,     0,    82,    83,     0,     0,     6,    84,
    -119,     7,     8,     9,    10,     0,     0,     0,     0,    11,
      12,    13,     0,     0,     0,     0,     0,     0,     0,     0,
      85,    86,     0,     0,    14,    15,     0,    16,    17,     0,
       0,   557,   163,   164,   165,   166,   167,   168,   169,   170,
     171,   172,     0,     0,     0,     0,     0,  -119,     0,     0,
       0,     0,     0,     0,     0,  -119,   156,   157,   158,     0,
     159,   160,   161,   162,   163,   164,   165,   166,   167,   168,
     169,   170,   171,   172,    18,   156,   157,   158,     0,   159,
     160,   161,   162,   163,   164,   165,   166,   167,   168,   169,
     170,   171,   172,     0,     0,     0,    16,     0,     0,     0,
       0,   156,   157,   158,   558,   159,   160,   161,   162,   163,
     164,   165,   166,   167,   168,   169,   170,   171,   172,     0,
     156,   157,   158,   625,   159,   160,   161,   162,   163,   164,
     165,   166,   167,   168,   169,   170,   171,   172,   164,   165,
     166,   167,   168,   169,   170,   171,   172
};

static const short int yycheck[] =
{
       3,     3,     5,     5,     3,     3,     5,     5,    11,    12,
      13,    53,    51,    40,    41,    24,    29,    30,    31,    22,
     117,    24,   122,   206,   103,   121,    23,    24,   228,   176,
      33,    33,   188,   147,    33,    33,   422,   114,   284,    59,
      75,    76,    45,   108,     1,    22,    81,   556,    51,   386,
      53,    65,    87,   226,   118,   183,    59,    84,    24,   232,
     135,   214,    97,   135,    77,     1,   463,     9,    45,   444,
       1,   446,    30,    77,    10,    41,    53,    81,    38,    38,
      38,   380,    38,   484,   383,   182,   113,     3,     4,   185,
      27,   104,     3,     4,     3,     4,     0,   100,     3,     4,
     103,    58,   105,   504,   204,   108,   109,   127,    84,   570,
       0,   448,   509,     0,     5,   118,    76,    76,    84,    27,
      76,    58,    59,    30,   127,   152,   139,   154,   105,    37,
      38,    39,   109,   135,    76,   291,    58,   103,   215,    77,
      48,   118,    33,    81,    58,    50,    82,   294,    56,   226,
     177,    82,   661,   281,    77,   232,   220,   184,   223,   287,
     224,   622,   175,   560,   239,   178,    82,   239,   188,   135,
     416,    82,     3,    82,   209,     5,   152,     7,   154,    76,
     183,   647,   643,   649,    81,   646,   152,    76,   154,   650,
      27,    76,    81,    30,    30,    58,    81,   658,    35,    30,
     586,     4,   229,     6,     7,   208,    58,    76,     7,    12,
      13,    14,    81,   121,   680,   681,    82,   220,   253,    50,
     223,   224,    58,    59,   132,    28,   240,    58,   242,    82,
     605,    30,    82,   260,   247,   696,   697,   239,    30,   236,
      77,   238,   395,   220,    81,    58,    59,   224,    76,     3,
     327,    50,   329,     7,   591,    81,   403,     9,   372,    58,
      59,    35,   289,    76,    58,    59,    58,    59,   468,    76,
     426,   291,   238,   239,    77,    78,    30,   185,   281,   407,
     293,   284,    76,    57,   287,    59,   365,   366,    58,    59,
     443,   300,    76,   446,   631,    76,    50,   300,    77,    78,
      81,    58,   299,   300,    58,   314,    76,     3,     4,   406,
      78,   219,   408,     3,     4,   412,    77,   413,   395,    77,
      81,    30,   335,    81,     1,   481,    76,     4,     5,     6,
       7,    58,    59,    10,   300,    12,    13,    14,   466,   467,
      30,    50,    50,    51,    52,   473,   474,     3,   314,    58,
      59,    28,     3,     4,     5,     6,     7,   434,    58,    59,
      50,    77,   365,   366,    78,    81,   369,   444,    58,   446,
      76,     3,     4,    76,    30,     4,     5,     6,     7,   376,
     377,   394,   424,    12,    13,    14,    77,   501,   365,   366,
      81,    77,    77,    77,    50,    81,   435,    81,    30,    28,
      82,    30,    58,    59,   407,    82,   426,     5,     6,     7,
      38,   377,    58,   416,    12,    13,    14,   227,    50,   422,
      77,   424,    27,   233,    81,     9,    58,    59,     6,     7,
     407,   241,   435,    83,    12,    13,    14,    58,    59,   151,
     453,    77,   469,    35,   156,   157,    77,   424,    77,   161,
     162,   163,   164,   165,   166,   167,   168,   169,   170,   171,
     172,   481,    35,   466,   467,   638,    81,   640,     3,     4,
     473,   474,     7,     1,   501,     3,     4,    78,   491,    58,
      59,     1,   517,    76,     4,     5,     6,     7,   501,   466,
     467,    76,    12,    13,    14,    30,   473,   474,   501,   501,
     408,    76,   501,   501,    38,   413,   689,    76,    28,   623,
      76,   538,    77,    78,    76,    50,   699,   617,    77,    78,
      83,   556,    83,    58,    59,    76,   539,    35,   605,    45,
      46,    47,    48,    49,    50,    51,    52,   546,    91,    92,
      83,   568,    78,   546,    32,   572,   588,   586,   545,   546,
     262,   263,   579,   556,   556,   669,   670,   556,   556,    78,
       3,   638,    82,   640,     7,   466,   467,   594,     5,     6,
       7,    78,    38,    83,   601,    12,    13,    14,   388,   389,
     546,    76,   392,   586,     3,   588,   613,    30,    48,    49,
      50,    51,    52,    30,    77,    81,   623,    78,    78,   409,
     410,   411,    78,    38,   414,   415,    38,    50,    78,    81,
     623,   588,    83,     3,     4,    58,    59,     7,     4,    78,
       6,     7,   334,    78,    38,    58,    12,    13,    14,   439,
      58,    53,    54,    58,   346,    57,    58,    59,    60,    38,
      30,    77,    28,    77,    30,   648,   648,   674,     7,   648,
     648,    38,    16,    77,    76,    78,    77,    58,   661,   661,
      50,    77,   661,   661,    50,    77,    58,   379,    58,    76,
      17,    77,    58,    59,    76,     9,    76,     1,   488,     3,
       4,     5,     6,     7,     8,     9,   398,    11,    12,    13,
      14,    15,    77,    17,    18,    19,    20,    21,    22,    23,
      24,    25,    26,    27,    28,    29,    30,    31,    76,    33,
      34,    77,    77,   523,    77,    77,    40,    58,    76,    43,
     432,    81,    77,    76,    48,    49,    50,    76,   571,    53,
      54,    77,    77,   215,    58,    55,   294,   425,     4,     5,
       6,     7,   454,   191,   293,   432,    12,    13,    14,   462,
     337,   463,   464,    77,    78,    79,    80,   567,    82,   507,
     239,     1,    28,     3,     4,   329,   434,   335,     8,     9,
     247,    11,   484,   583,   444,   487,   571,   396,     4,     5,
       6,     7,   446,   623,   623,   677,    12,    13,    14,    29,
     288,    31,   504,    33,    34,   507,   675,   509,   369,    -1,
      40,    -1,    28,    43,    30,    -1,    -1,    -1,    48,    49,
      50,    77,   524,    53,    54,    -1,    -1,    57,    58,    59,
       1,    -1,   534,     4,     5,     6,     7,    -1,    -1,    10,
      -1,    12,    13,    14,    -1,    -1,    -1,    -1,    78,    79,
      80,    -1,    82,    -1,    -1,   557,    -1,    28,   560,    30,
       1,    77,     3,     4,     5,     6,     7,     8,     9,    -1,
      11,    12,    13,    14,    15,    -1,    17,    18,    19,    20,
      21,    22,    23,    24,    25,    26,    27,    28,    29,    30,
      31,    -1,    33,    34,    -1,    -1,    -1,    -1,    -1,    40,
      -1,    -1,    43,    -1,    -1,    76,   608,    48,    49,    50,
      -1,    -1,    53,    54,    53,    54,    -1,    58,    57,    58,
      59,    60,    -1,    -1,    -1,     4,     5,     6,     7,    -1,
      -1,    -1,    -1,    12,    13,    14,    77,    78,    79,    80,
       1,    82,     3,     4,     5,     6,     7,     8,     9,    28,
      11,    12,    13,    14,    15,    -1,    17,    18,    19,    20,
      21,    22,    23,    24,    25,    26,    27,    28,    29,    30,
      31,    -1,    33,    34,    -1,    -1,    -1,    -1,    -1,    40,
      -1,    -1,    43,    -1,    -1,    -1,    -1,    48,    49,    50,
      -1,    -1,    53,    54,    -1,    -1,    -1,    58,    -1,     1,
      -1,    -1,     4,    -1,     6,     7,    -1,    -1,    -1,    -1,
      12,    13,    14,    -1,    -1,    -1,    77,    -1,    79,    80,
       1,    82,     3,     4,    -1,    -1,    28,     8,     9,    31,
      11,     3,     4,    -1,    15,    -1,    17,    18,    19,    20,
      21,    22,    23,    24,    25,    26,    27,    -1,    29,    -1,
      31,    -1,    33,    34,    -1,    -1,    -1,    -1,    30,    40,
      -1,    -1,    43,    -1,    -1,    -1,    38,    48,    49,    50,
      -1,    -1,    53,    54,    -1,    77,    78,    58,    50,    -1,
      -1,    27,    -1,    -1,    30,    -1,    58,    -1,    -1,    35,
      -1,    -1,    -1,    -1,    -1,    -1,    77,    -1,    79,    80,
       1,    82,     3,     4,    -1,    -1,    -1,     8,     9,    -1,
      11,    -1,    58,    59,    15,    -1,    17,    18,    19,    20,
      21,    22,    23,    24,    25,    26,    27,    -1,    29,    -1,
      31,    77,    33,    34,    -1,    81,    -1,    -1,    -1,    40,
      -1,    -1,    43,    -1,    -1,    -1,    -1,    48,    49,    50,
      -1,    -1,    53,    54,    -1,    -1,     1,    58,     3,     4,
      -1,     6,     7,     8,     9,    -1,    11,    12,    13,    14,
      -1,    -1,    -1,    -1,    -1,    -1,    77,    -1,    79,    80,
      -1,    82,    -1,    28,    29,    -1,    31,    -1,    33,    34,
      -1,    -1,    -1,    -1,    -1,    40,    -1,    -1,    43,    -1,
      -1,    -1,    -1,    48,    49,    50,    -1,    -1,    53,    54,
      -1,    -1,     1,    58,     3,     4,    -1,    -1,    -1,     8,
       9,    -1,    11,     4,     5,     6,     7,    -1,    -1,    -1,
      -1,    12,    13,    14,    79,    80,    -1,    82,    -1,    -1,
      29,    -1,    31,    -1,    33,    34,    -1,    28,    -1,    30,
      31,    40,    -1,    -1,    43,    -1,    -1,    -1,    -1,    48,
      49,    50,    -1,    -1,    53,    54,    -1,    -1,    57,    58,
      59,     1,    -1,     3,    -1,    -1,    -1,    -1,     8,     9,
      -1,    11,    46,    47,    48,    49,    50,    51,    52,    78,
      79,    80,    -1,    82,    -1,    -1,    -1,    -1,    -1,    29,
      -1,    31,    -1,    33,    34,    35,    -1,    -1,    -1,    -1,
      40,    -1,    -1,    43,    -1,    -1,    -1,    -1,    48,    49,
      50,    -1,    -1,    53,    54,    -1,    -1,    57,    58,    59,
       1,    -1,     3,    -1,    -1,    -1,    -1,     8,     9,    -1,
      11,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    79,
      80,    -1,    82,    -1,    -1,    -1,    -1,    -1,    29,    -1,
      31,    -1,    33,    34,    -1,    -1,    -1,    -1,    -1,    40,
      -1,    -1,    43,    -1,    -1,    -1,    -1,    48,    49,    50,
      -1,    -1,    53,    54,     1,    -1,     3,    58,    -1,    -1,
      -1,     8,     9,     1,    11,    -1,     4,     5,     6,     7,
      -1,    -1,    -1,    -1,    12,    13,    14,    -1,    79,    80,
      -1,    82,    29,    -1,    31,    -1,    33,    34,    -1,    27,
      28,    -1,    30,    40,    -1,    -1,    43,    35,    -1,    -1,
      -1,    48,    49,    50,    -1,    -1,    53,    54,    -1,    -1,
      -1,    58,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      58,    59,    -1,    -1,    -1,     1,    -1,    -1,     4,     5,
       6,     7,    79,    80,    -1,    82,    12,    13,    14,    77,
      -1,    -1,    -1,    81,    82,    -1,    -1,    -1,    -1,    -1,
      -1,    27,    28,    -1,    30,    -1,    -1,    -1,     1,    35,
      -1,     4,     5,     6,     7,    -1,    -1,     3,    -1,    12,
      13,    14,     8,     9,    -1,    11,    -1,    -1,    -1,    -1,
      -1,    -1,    58,    59,    27,    28,    -1,    30,    -1,    -1,
      -1,    -1,    35,    29,    -1,    31,    -1,    33,    34,    -1,
      -1,    77,    -1,    -1,    40,    81,    82,    43,    -1,    -1,
      -1,    -1,    48,    49,    50,    -1,    -1,    53,    54,    -1,
       3,    -1,    58,    -1,    -1,     8,     9,    -1,    11,    -1,
      -1,    -1,    -1,    -1,    77,    -1,    -1,    -1,    81,    82,
      -1,    -1,    -1,    79,    80,    -1,    29,    83,    31,    -1,
      33,    34,    -1,    -1,    -1,    -1,    -1,    40,    -1,    -1,
      43,    -1,    -1,    -1,    -1,    48,    49,    50,    -1,    -1,
      53,    54,    -1,     3,    -1,    58,    -1,    -1,     8,     9,
       1,    11,     3,     4,     5,     6,     7,    -1,    -1,    10,
      -1,    12,    13,    14,    -1,    -1,    79,    80,    -1,    29,
      83,    31,    -1,    33,    34,    -1,    -1,    28,    -1,    30,
      40,    -1,    -1,    43,    -1,    -1,    -1,    -1,    48,    49,
      50,    -1,    -1,    53,    54,    -1,     3,    -1,    58,    -1,
      -1,     8,     9,    -1,    11,     1,    -1,    -1,     4,    -1,
       6,     7,    -1,    -1,    -1,    -1,    12,    13,    14,    79,
      80,    -1,    29,    83,    31,    76,    33,    34,    -1,    -1,
      -1,    -1,    28,    40,    -1,    31,    43,    -1,    -1,    -1,
      -1,    48,    49,    50,    -1,    -1,    53,    54,    -1,     3,
      -1,    58,    -1,    -1,     8,     9,    -1,    11,     4,     5,
       6,     7,    -1,    -1,    10,    -1,    12,    13,    14,    -1,
      -1,    -1,    79,    80,    -1,    29,    83,    31,    -1,    33,
      34,    -1,    28,    -1,    30,    -1,    40,    -1,    -1,    43,
      -1,    -1,    -1,    -1,    48,    49,    50,    -1,    -1,    53,
      54,    -1,     3,    -1,    58,    -1,    -1,     8,     9,    -1,
      11,     4,     5,     6,     7,    -1,    -1,    -1,    -1,    12,
      13,    14,    -1,    -1,    -1,    79,    80,    -1,    29,    83,
      31,    -1,    33,    34,    -1,    28,    -1,    30,    -1,    40,
      -1,    -1,    43,    -1,    -1,    -1,    -1,    48,    49,    50,
      -1,    -1,    53,    54,    -1,     3,    -1,    58,    -1,    -1,
       8,     9,    37,    11,    39,    40,    41,    42,    43,    44,
      45,    46,    47,    48,    49,    50,    51,    52,    79,    80,
      -1,    29,    83,    31,    -1,    33,    34,    10,    -1,    -1,
      -1,    -1,    40,    -1,    -1,    43,    -1,    -1,    -1,    -1,
      48,    49,    50,    -1,    -1,    53,    54,    -1,    -1,    -1,
      58,    -1,    35,    36,    37,    38,    39,    40,    41,    42,
      43,    44,    45,    46,    47,    48,    49,    50,    51,    52,
      -1,    79,    80,    -1,    -1,    83,     3,     4,     5,     6,
       7,     8,     9,    -1,    11,    12,    13,    14,    15,    -1,
      17,    18,    19,    20,    21,    22,    23,    24,    25,    26,
      27,    28,    29,    30,    31,    -1,    33,    34,    -1,    -1,
      -1,    -1,    -1,    40,    -1,    -1,    43,    -1,    -1,    -1,
      -1,    48,    49,    50,    -1,    -1,    53,    54,    -1,    -1,
      -1,    58,    35,    36,    37,    38,    39,    40,    41,    42,
      43,    44,    45,    46,    47,    48,    49,    50,    51,    52,
      77,    -1,    79,    80,    -1,    82,     3,     4,    -1,    -1,
      -1,     8,     9,    -1,    11,    -1,    -1,    -1,    15,    -1,
      17,    18,    19,    20,    21,    22,    23,    24,    25,    26,
      27,    -1,    29,    -1,    31,    -1,    33,    34,    -1,    -1,
      -1,    -1,    -1,    40,    -1,    -1,    43,    -1,    -1,    -1,
      -1,    48,    49,    50,    -1,    -1,    53,    54,     3,    -1,
      -1,    58,    -1,     8,     9,    -1,    11,    40,    41,    42,
      43,    44,    45,    46,    47,    48,    49,    50,    51,    52,
      77,    -1,    79,    80,    29,    82,    31,    -1,    33,    34,
      -1,    -1,    -1,    -1,    -1,    40,    -1,    -1,    43,    -1,
      -1,    -1,    -1,    48,    49,    50,    -1,    -1,    53,    54,
      -1,    -1,    -1,    58,     3,     4,     5,     6,     7,     8,
       9,    -1,    11,    12,    13,    14,    -1,    -1,    -1,    -1,
      -1,    -1,    -1,    -1,    79,    80,    -1,    82,    -1,    28,
      29,    30,    31,    -1,    33,    34,    -1,    -1,    -1,    -1,
      -1,    40,    -1,    -1,    43,    -1,    -1,    -1,    -1,    48,
      49,    50,    -1,    -1,    53,    54,    -1,     3,     4,    58,
       6,     7,     8,     9,    -1,    11,    12,    13,    14,    42,
      43,    44,    45,    46,    47,    48,    49,    50,    51,    52,
      79,    80,    28,    29,    -1,    31,    -1,    33,    34,    -1,
       3,    -1,    -1,    -1,    40,     8,     9,    43,    11,    -1,
      -1,    -1,    48,    49,    50,    -1,    -1,    53,    54,    -1,
      -1,    -1,    58,    -1,    -1,    -1,    29,    -1,    31,    -1,
      33,    34,    -1,     3,    -1,    -1,    -1,    40,     8,     9,
      43,    11,    -1,    79,    80,    48,    49,    50,    -1,    -1,
      53,    54,    -1,    -1,    -1,    58,    -1,    -1,    -1,    29,
      -1,    31,    -1,    33,    34,    -1,    -1,    -1,    -1,    -1,
      40,    -1,    -1,    43,    77,    -1,    79,    80,    48,    49,
      50,    -1,    -1,    53,    54,     3,    -1,    -1,    58,    -1,
       8,     9,    -1,    11,    41,    42,    43,    44,    45,    46,
      47,    48,    49,    50,    51,    52,    -1,    77,    -1,    79,
      80,    29,    -1,    31,    -1,    33,    34,    -1,     3,    -1,
      -1,    -1,    40,     8,     9,    43,    11,    -1,    -1,    -1,
      48,    49,    50,    -1,    -1,    53,    54,    -1,    -1,    -1,
      58,    -1,    -1,    -1,    29,    -1,    31,    -1,    33,    34,
      -1,     3,    -1,    -1,    -1,    40,     8,     9,    43,    11,
      -1,    79,    80,    48,    49,    50,    -1,    -1,    53,    54,
      -1,    -1,    -1,    58,    -1,    -1,    -1,    29,    -1,    31,
      -1,    33,    34,    -1,     3,    -1,    -1,    -1,    40,     8,
       9,    43,    11,    -1,    79,    80,    48,    49,    50,    -1,
      -1,    53,    54,    -1,    -1,    -1,    58,    -1,    -1,    -1,
      29,    -1,    31,    -1,    33,    34,    -1,    -1,    -1,    -1,
      -1,    40,    -1,    -1,    43,    -1,    -1,    79,    80,    48,
      49,    50,    -1,    -1,    53,    54,    -1,    -1,     1,    58,
       3,     4,     5,     6,     7,    -1,    -1,    -1,    -1,    12,
      13,    14,    -1,    -1,    -1,    -1,    -1,    -1,    -1,    -1,
      79,    80,    -1,    -1,    27,    28,    -1,    30,    31,    -1,
      -1,    10,    43,    44,    45,    46,    47,    48,    49,    50,
      51,    52,    -1,    -1,    -1,    -1,    -1,    50,    -1,    -1,
      -1,    -1,    -1,    -1,    -1,    58,    35,    36,    37,    -1,
      39,    40,    41,    42,    43,    44,    45,    46,    47,    48,
      49,    50,    51,    52,    77,    35,    36,    37,    -1,    39,
      40,    41,    42,    43,    44,    45,    46,    47,    48,    49,
      50,    51,    52,    -1,    -1,    -1,    30,    -1,    -1,    -1,
      -1,    35,    36,    37,    83,    39,    40,    41,    42,    43,
      44,    45,    46,    47,    48,    49,    50,    51,    52,    -1,
      35,    36,    37,    83,    39,    40,    41,    42,    43,    44,
      45,    46,    47,    48,    49,    50,    51,    52,    44,    45,
      46,    47,    48,    49,    50,    51,    52
};

/* YYSTOS[STATE-NUM] -- The (internal number of the) accessing
   symbol of state STATE-NUM.  */
static const unsigned char yystos[] =
{
       0,    85,    86,    87,     0,    88,     1,     4,     5,     6,
       7,    12,    13,    14,    27,    28,    30,    31,    77,    89,
      90,    91,   123,   126,   130,   131,   134,   144,   145,   169,
     170,   171,   172,   244,    89,    77,    78,   144,   144,   144,
      58,    58,    58,     3,    50,    58,   137,   141,   144,   168,
      77,   123,    77,   123,   131,   134,   144,     5,     7,   127,
     145,     3,     4,    82,    98,    82,    98,    82,    98,    89,
       3,     8,     9,    11,    29,    33,    34,    40,    43,    48,
      49,    50,    53,    54,    58,    79,    80,    99,   100,   102,
     103,   104,   105,   106,   108,   114,   116,   244,     7,   100,
     132,   134,   186,   188,    58,   189,   168,    77,    81,   124,
       1,    27,    58,    59,    96,   138,     4,    50,    58,   136,
     139,   144,   165,   166,   168,   137,   168,   127,     5,     6,
       7,   135,   144,   172,   179,   180,    82,   179,    82,   176,
      82,   106,   106,    98,   106,     1,   100,   115,   186,   106,
      76,    81,    58,   103,    58,   103,    35,    36,    37,    39,
      40,    41,    42,    43,    44,    45,    46,    47,    48,    49,
      50,    51,    52,    53,    54,    57,    58,    59,    60,     9,
     106,    76,    50,    58,    59,   144,   187,   190,   133,    76,
       7,   134,   187,     5,     6,     7,    98,   146,   147,   148,
       7,   168,    76,   139,   165,   168,    58,   239,   240,    50,
      83,   100,     1,   117,   118,   119,   194,   206,   143,   144,
     189,   166,    77,    81,   124,     1,    92,   138,    58,    59,
      77,     1,    94,    78,     1,    77,   132,   181,   188,   244,
     173,    78,   174,     1,    98,   184,   185,   175,    76,    76,
      82,   200,   201,    76,    77,   108,   186,   186,   108,   108,
     111,   113,   110,   109,   108,   108,   108,   108,   108,   108,
     108,   108,   108,   108,   108,   108,    98,   101,   102,   100,
      98,   189,   190,   232,   233,    83,   100,   124,    58,    59,
     135,   133,    76,    81,    58,   116,     1,     3,    10,   126,
     130,   234,   236,   237,   238,   241,   242,    83,    83,    77,
      97,   194,    10,   118,   207,    35,   166,    76,   139,   166,
     117,   143,   239,    83,   100,   117,   143,   123,    77,   123,
     181,   179,   143,   179,    35,    81,   178,   184,    78,   195,
      76,    82,   106,    76,    76,   100,    38,   108,   108,    76,
      83,   190,    76,   234,    83,   190,   232,    83,   100,    76,
     147,     3,   101,    76,    76,   123,   123,    76,    77,    81,
      76,    81,     1,   199,   201,   120,   128,   131,   134,   142,
      93,    35,    83,    95,   182,   183,   206,   182,    78,    78,
     108,   185,    78,   178,    32,   196,   197,   198,   107,    38,
     108,    83,    76,    81,    76,     4,    50,    58,   144,   167,
     168,   187,    50,   144,   168,   187,   235,    10,   238,     3,
     201,    77,   123,    77,   123,   134,   129,     1,    82,   108,
     149,   199,   140,   199,    81,   207,   143,   143,   143,    78,
      98,   243,     1,   121,   122,   191,   192,   194,   206,   209,
     198,     1,     3,    57,    59,    82,    98,   108,   151,   152,
     153,   155,   157,   158,   112,   102,   189,   124,    58,    59,
     143,   143,   143,   189,   124,   143,   143,   234,   136,   137,
     168,   129,     5,   135,   150,   149,   183,    38,   165,   143,
      77,    81,    78,   194,   121,   191,   193,    78,   121,   194,
     209,   207,    98,   108,   156,    38,    78,    81,   177,    35,
     158,   155,   108,    76,   167,   167,   239,    50,    83,   100,
      77,    77,   151,   108,    38,   143,    98,    78,     4,    15,
      17,    18,    19,    20,    21,    22,    23,    24,    25,    26,
      27,    77,    98,   100,   125,   126,   130,   201,   202,   203,
     204,   210,   211,   222,   223,   225,   244,    10,    83,   151,
     154,   153,   155,    83,    83,    78,   143,   108,    58,   213,
     205,    58,    58,   108,    38,    77,    77,    77,   100,    50,
      98,     7,   226,    38,    77,    77,   123,    77,   123,    16,
       1,   206,   208,     1,    58,   125,   108,    78,   155,   143,
     100,    58,   208,   100,   114,   195,   227,   100,    10,    38,
      77,   100,    77,    58,   143,   136,   159,   165,   137,   162,
     168,     1,   212,   207,   100,    83,    76,   100,    17,    76,
     121,   206,    77,    76,   108,    77,   100,    77,   160,    77,
     163,   208,   211,   225,    76,    76,   224,   218,   207,   215,
     221,    38,    38,    76,   117,   117,   208,    77,   214,   208,
     227,   244,   227,   208,     9,   228,   229,   230,    77,   161,
     164,   208,    77,    77,    58,    38,    76,    81,   201,   201,
     219,   216,   100,   228,    77,   230,   227,   227,    76,    38,
      76,    76,    76,   116,   231,    77,   220,   217,    76,    81,
     208,   208,    77,   116
};

#if ! defined (YYSIZE_T) && defined (__SIZE_TYPE__)
# define YYSIZE_T __SIZE_TYPE__
#endif
#if ! defined (YYSIZE_T) && defined (size_t)
# define YYSIZE_T size_t
#endif
#if ! defined (YYSIZE_T)
# if defined (__STDC__) || defined (__cplusplus)
#  include <stddef.h> /* INFRINGES ON USER NAME SPACE */
#  define YYSIZE_T size_t
# endif
#endif
#if ! defined (YYSIZE_T)
# define YYSIZE_T unsigned int
#endif

#define yyerrok		(yyerrstatus = 0)
#define yyclearin	(yychar = YYEMPTY)
#define YYEMPTY		(-2)
#define YYEOF		0

#define YYACCEPT	goto yyacceptlab
#define YYABORT		goto yyabortlab
#define YYERROR		goto yyerrorlab


/* Like YYERROR except do call yyerror.  This remains here temporarily
   to ease the transition to the new meaning of YYERROR, for GCC.
   Once GCC version 2 has supplanted version 1, this can go.  */

#define YYFAIL		goto yyerrlab

#define YYRECOVERING()  (!!yyerrstatus)

#define YYBACKUP(Token, Value)					\
do								\
  if (yychar == YYEMPTY && yylen == 1)				\
    {								\
      yychar = (Token);						\
      yylval = (Value);						\
      yytoken = YYTRANSLATE (yychar);				\
      YYPOPSTACK;						\
      goto yybackup;						\
    }								\
  else								\
    { 								\
      yyerror ("syntax error: cannot back up");\
      YYERROR;							\
    }								\
while (0)

#define YYTERROR	1
#define YYERRCODE	256

/* YYLLOC_DEFAULT -- Compute the default location (before the actions
   are run).  */

#ifndef YYLLOC_DEFAULT
# define YYLLOC_DEFAULT(Current, Rhs, N)		\
   ((Current).first_line   = (Rhs)[1].first_line,	\
    (Current).first_column = (Rhs)[1].first_column,	\
    (Current).last_line    = (Rhs)[N].last_line,	\
    (Current).last_column  = (Rhs)[N].last_column)
#endif

/* YYLEX -- calling `yylex' with the right arguments.  */

#ifdef YYLEX_PARAM
# define YYLEX yylex (YYLEX_PARAM)
#else
# define YYLEX yylex ()
#endif

/* Enable debugging if requested.  */
#if YYDEBUG

# ifndef YYFPRINTF
#  include <stdio.h> /* INFRINGES ON USER NAME SPACE */
#  define YYFPRINTF fprintf
# endif

# define YYDPRINTF(Args)			\
do {						\
  if (yydebug)					\
    YYFPRINTF Args;				\
} while (0)

# define YYDSYMPRINT(Args)			\
do {						\
  if (yydebug)					\
    yysymprint Args;				\
} while (0)

# define YYDSYMPRINTF(Title, Token, Value, Location)		\
do {								\
  if (yydebug)							\
    {								\
      YYFPRINTF (stderr, "%s ", Title);				\
      yysymprint (stderr, 					\
                  Token, Value);	\
      YYFPRINTF (stderr, "\n");					\
    }								\
} while (0)

/*------------------------------------------------------------------.
| yy_stack_print -- Print the state stack from its BOTTOM up to its |
| TOP (included).                                                   |
`------------------------------------------------------------------*/

#if defined (__STDC__) || defined (__cplusplus)
static void
yy_stack_print (short int *bottom, short int *top)
#else
static void
yy_stack_print (bottom, top)
    short int *bottom;
    short int *top;
#endif
{
  YYFPRINTF (stderr, "Stack now");
  for (/* Nothing. */; bottom <= top; ++bottom)
    YYFPRINTF (stderr, " %d", *bottom);
  YYFPRINTF (stderr, "\n");
}

# define YY_STACK_PRINT(Bottom, Top)				\
do {								\
  if (yydebug)							\
    yy_stack_print ((Bottom), (Top));				\
} while (0)


/*------------------------------------------------.
| Report that the YYRULE is going to be reduced.  |
`------------------------------------------------*/

#if defined (__STDC__) || defined (__cplusplus)
static void
yy_reduce_print (int yyrule)
#else
static void
yy_reduce_print (yyrule)
    int yyrule;
#endif
{
  int yyi;
  unsigned int yylno = yyrline[yyrule];
  YYFPRINTF (stderr, "Reducing stack by rule %d (line %u), ",
             yyrule - 1, yylno);
  /* Print the symbols being reduced, and their result.  */
  for (yyi = yyprhs[yyrule]; 0 <= yyrhs[yyi]; yyi++)
    YYFPRINTF (stderr, "%s ", yytname [yyrhs[yyi]]);
  YYFPRINTF (stderr, "-> %s\n", yytname [yyr1[yyrule]]);
}

# define YY_REDUCE_PRINT(Rule)		\
do {					\
  if (yydebug)				\
    yy_reduce_print (Rule);		\
} while (0)

/* Nonzero means print parse trace.  It is left uninitialized so that
   multiple parsers can coexist.  */
int yydebug;
#else /* !YYDEBUG */
# define YYDPRINTF(Args)
# define YYDSYMPRINT(Args)
# define YYDSYMPRINTF(Title, Token, Value, Location)
# define YY_STACK_PRINT(Bottom, Top)
# define YY_REDUCE_PRINT(Rule)
#endif /* !YYDEBUG */


/* YYINITDEPTH -- initial size of the parser's stacks.  */
#ifndef	YYINITDEPTH
# define YYINITDEPTH 200
#endif

/* YYMAXDEPTH -- maximum size the stacks can grow to (effective only
   if the built-in stack extension method is used).

   Do not make this value too large; the results are undefined if
   SIZE_MAX < YYSTACK_BYTES (YYMAXDEPTH)
   evaluated with infinite-precision integer arithmetic.  */

#if defined (YYMAXDEPTH) && YYMAXDEPTH == 0
# undef YYMAXDEPTH
#endif

#ifndef YYMAXDEPTH
# define YYMAXDEPTH 10000
#endif



#if YYERROR_VERBOSE

# ifndef yystrlen
#  if defined (__GLIBC__) && defined (_STRING_H)
#   define yystrlen strlen
#  else
/* Return the length of YYSTR.  */
static YYSIZE_T
#   if defined (__STDC__) || defined (__cplusplus)
yystrlen (const char *yystr)
#   else
yystrlen (yystr)
     const char *yystr;
#   endif
{
  register const char *yys = yystr;

  while (*yys++ != '\0')
    continue;

  return yys - yystr - 1;
}
#  endif
# endif

# ifndef yystpcpy
#  if defined (__GLIBC__) && defined (_STRING_H) && defined (_GNU_SOURCE)
#   define yystpcpy stpcpy
#  else
/* Copy YYSRC to YYDEST, returning the address of the terminating '\0' in
   YYDEST.  */
static char *
#   if defined (__STDC__) || defined (__cplusplus)
yystpcpy (char *yydest, const char *yysrc)
#   else
yystpcpy (yydest, yysrc)
     char *yydest;
     const char *yysrc;
#   endif
{
  register char *yyd = yydest;
  register const char *yys = yysrc;

  while ((*yyd++ = *yys++) != '\0')
    continue;

  return yyd - 1;
}
#  endif
# endif

#endif /* !YYERROR_VERBOSE */



#if YYDEBUG
/*--------------------------------.
| Print this symbol on YYOUTPUT.  |
`--------------------------------*/

#if defined (__STDC__) || defined (__cplusplus)
static void
yysymprint (FILE *yyoutput, int yytype, YYSTYPE *yyvaluep)
#else
static void
yysymprint (yyoutput, yytype, yyvaluep)
    FILE *yyoutput;
    int yytype;
    YYSTYPE *yyvaluep;
#endif
{
  /* Pacify ``unused variable'' warnings.  */
  (void) yyvaluep;

  if (yytype < YYNTOKENS)
    {
      YYFPRINTF (yyoutput, "token %s (", yytname[yytype]);
# ifdef YYPRINT
      YYPRINT (yyoutput, yytoknum[yytype], *yyvaluep);
# endif
    }
  else
    YYFPRINTF (yyoutput, "nterm %s (", yytname[yytype]);

  switch (yytype)
    {
      default:
        break;
    }
  YYFPRINTF (yyoutput, ")");
}

#endif /* ! YYDEBUG */
/*-----------------------------------------------.
| Release the memory associated to this symbol.  |
`-----------------------------------------------*/

#if defined (__STDC__) || defined (__cplusplus)
static void
yydestruct (int yytype, YYSTYPE *yyvaluep)
#else
static void
yydestruct (yytype, yyvaluep)
    int yytype;
    YYSTYPE *yyvaluep;
#endif
{
  /* Pacify ``unused variable'' warnings.  */
  (void) yyvaluep;

  switch (yytype)
    {

      default:
        break;
    }
}


/* Prevent warnings from -Wmissing-prototypes.  */

#ifdef YYPARSE_PARAM
# if defined (__STDC__) || defined (__cplusplus)
int yyparse (void *YYPARSE_PARAM);
# else
int yyparse ();
# endif
#else /* ! YYPARSE_PARAM */
#if defined (__STDC__) || defined (__cplusplus)
int yyparse (void);
#else
int yyparse ();
#endif
#endif /* ! YYPARSE_PARAM */



/* The lookahead symbol.  */
int yychar;

/* The semantic value of the lookahead symbol.  */
YYSTYPE yylval;

/* Number of syntax errors so far.  */
int yynerrs;



/*----------.
| yyparse.  |
`----------*/

#ifdef YYPARSE_PARAM
# if defined (__STDC__) || defined (__cplusplus)
int yyparse (void *YYPARSE_PARAM)
# else
int yyparse (YYPARSE_PARAM)
  void *YYPARSE_PARAM;
# endif
#else /* ! YYPARSE_PARAM */
#if defined (__STDC__) || defined (__cplusplus)
int
yyparse (void)
#else
int
yyparse ()

#endif
#endif
{
  
  register int yystate;
  register int yyn;
  int yyresult;
  /* Number of tokens to shift before error messages enabled.  */
  int yyerrstatus;
  /* Lookahead token as an internal (translated) token number.  */
  int yytoken = 0;

  /* Three stacks and their tools:
     `yyss': related to states,
     `yyvs': related to semantic values,
     `yyls': related to locations.

     Refer to the stacks thru separate pointers, to allow yyoverflow
     to reallocate them elsewhere.  */

  /* The state stack.  */
  short int yyssa[YYINITDEPTH];
  short int *yyss = yyssa;
  register short int *yyssp;

  /* The semantic value stack.  */
  YYSTYPE yyvsa[YYINITDEPTH];
  YYSTYPE *yyvs = yyvsa;
  register YYSTYPE *yyvsp;



#define YYPOPSTACK   (yyvsp--, yyssp--)

  YYSIZE_T yystacksize = YYINITDEPTH;

  /* The variables used to return semantic value and location from the
     action routines.  */
  YYSTYPE yyval;


  /* When reducing, the number of symbols on the RHS of the reduced
     rule.  */
  int yylen;

  YYDPRINTF ((stderr, "Starting parse\n"));

  yystate = 0;
  yyerrstatus = 0;
  yynerrs = 0;
  yychar = YYEMPTY;		/* Cause a token to be read.  */

  /* Initialize stack pointers.
     Waste one element of value and location stack
     so that they stay on the same level as the state stack.
     The wasted elements are never initialized.  */

  yyssp = yyss;
  yyvsp = yyvs;


  goto yysetstate;

/*------------------------------------------------------------.
| yynewstate -- Push a new state, which is found in yystate.  |
`------------------------------------------------------------*/
 yynewstate:
  /* In all cases, when you get here, the value and location stacks
     have just been pushed. so pushing a state here evens the stacks.
     */
  yyssp++;

 yysetstate:
  *yyssp = yystate;

  if (yyss + yystacksize - 1 <= yyssp)
    {
      /* Get the current used size of the three stacks, in elements.  */
      YYSIZE_T yysize = yyssp - yyss + 1;

#ifdef yyoverflow
      {
	/* Give user a chance to reallocate the stack. Use copies of
	   these so that the &'s don't force the real ones into
	   memory.  */
	YYSTYPE *yyvs1 = yyvs;
	short int *yyss1 = yyss;


	/* Each stack pointer address is followed by the size of the
	   data in use in that stack, in bytes.  This used to be a
	   conditional around just the two extra args, but that might
	   be undefined if yyoverflow is a macro.  */
	yyoverflow ("parser stack overflow",
		    &yyss1, yysize * sizeof (*yyssp),
		    &yyvs1, yysize * sizeof (*yyvsp),

		    &yystacksize);

	yyss = yyss1;
	yyvs = yyvs1;
      }
#else /* no yyoverflow */
# ifndef YYSTACK_RELOCATE
      goto yyoverflowlab;
# else
      /* Extend the stack our own way.  */
      if (YYMAXDEPTH <= yystacksize)
	goto yyoverflowlab;
      yystacksize *= 2;
      if (YYMAXDEPTH < yystacksize)
	yystacksize = YYMAXDEPTH;

      {
	short int *yyss1 = yyss;
	union yyalloc *yyptr =
	  (union yyalloc *) YYSTACK_ALLOC (YYSTACK_BYTES (yystacksize));
	if (! yyptr)
	  goto yyoverflowlab;
	YYSTACK_RELOCATE (yyss);
	YYSTACK_RELOCATE (yyvs);

#  undef YYSTACK_RELOCATE
	if (yyss1 != yyssa)
	  YYSTACK_FREE (yyss1);
      }
# endif
#endif /* no yyoverflow */

      yyssp = yyss + yysize - 1;
      yyvsp = yyvs + yysize - 1;


      YYDPRINTF ((stderr, "Stack size increased to %lu\n",
		  (unsigned long int) yystacksize));

      if (yyss + yystacksize - 1 <= yyssp)
	YYABORT;
    }

  YYDPRINTF ((stderr, "Entering state %d\n", yystate));

  goto yybackup;

/*-----------.
| yybackup.  |
`-----------*/
yybackup:

/* Do appropriate processing given the current state.  */
/* Read a lookahead token if we need one and don't already have one.  */
/* yyresume: */

  /* First try to decide what to do without reference to lookahead token.  */

  yyn = yypact[yystate];
  if (yyn == YYPACT_NINF)
    goto yydefault;

  /* Not known => get a lookahead token if don't already have one.  */

  /* YYCHAR is either YYEMPTY or YYEOF or a valid lookahead symbol.  */
  if (yychar == YYEMPTY)
    {
      YYDPRINTF ((stderr, "Reading a token: "));
      yychar = YYLEX;
    }

  if (yychar <= YYEOF)
    {
      yychar = yytoken = YYEOF;
      YYDPRINTF ((stderr, "Now at end of input.\n"));
    }
  else
    {
      yytoken = YYTRANSLATE (yychar);
      YYDSYMPRINTF ("Next token is", yytoken, &yylval, &yylloc);
    }

  /* If the proper action on seeing token YYTOKEN is to reduce or to
     detect an error, take that action.  */
  yyn += yytoken;
  if (yyn < 0 || YYLAST < yyn || yycheck[yyn] != yytoken)
    goto yydefault;
  yyn = yytable[yyn];
  if (yyn <= 0)
    {
      if (yyn == 0 || yyn == YYTABLE_NINF)
	goto yyerrlab;
      yyn = -yyn;
      goto yyreduce;
    }

  if (yyn == YYFINAL)
    YYACCEPT;

  /* Shift the lookahead token.  */
  YYDPRINTF ((stderr, "Shifting token %s, ", yytname[yytoken]));

  /* Discard the token being shifted unless it is eof.  */
  if (yychar != YYEOF)
    yychar = YYEMPTY;

  *++yyvsp = yylval;


  /* Count tokens shifted since error; after three, turn off error
     status.  */
  if (yyerrstatus)
    yyerrstatus--;

  yystate = yyn;
  goto yynewstate;


/*-----------------------------------------------------------.
| yydefault -- do the default action for the current state.  |
`-----------------------------------------------------------*/
yydefault:
  yyn = yydefact[yystate];
  if (yyn == 0)
    goto yyerrlab;
  goto yyreduce;


/*-----------------------------.
| yyreduce -- Do a reduction.  |
`-----------------------------*/
yyreduce:
  /* yyn is the number of a rule to reduce with.  */
  yylen = yyr2[yyn];

  /* If YYLEN is nonzero, implement the default value of the action:
     `$$ = $1'.

     Otherwise, the following line sets YYVAL to garbage.
     This behavior is undocumented and Bison
     users should not rely upon it.  Assigning to YYVAL
     unconditionally makes the parser a bit smaller, and it avoids a
     GCC warning that YYVAL may be used uninitialized.  */
  yyval = yyvsp[1-yylen];


  YY_REDUCE_PRINT (yyn);
  switch (yyn)
    {
        case 2:
#line 236 "c-parse.y"
    { if (pedantic)
		    pedwarn ("ANSI C forbids an empty source file");
		  finish_file ();
		;}
    break;

  case 3:
#line 241 "c-parse.y"
    {
		  /* In case there were missing closebraces,
		     get us back to the global binding level.  */
		  while (! global_bindings_p ())
		    poplevel (0, 0, 0);
		  finish_file ();
		;}
    break;

  case 4:
#line 255 "c-parse.y"
    {yyval.ttype = NULL_TREE; ;}
    break;

  case 6:
#line 256 "c-parse.y"
    {yyval.ttype = NULL_TREE; ;}
    break;

  case 10:
#line 263 "c-parse.y"
    { STRIP_NOPS (yyvsp[-2].ttype);
		  if ((TREE_CODE (yyvsp[-2].ttype) == ADDR_EXPR
		       && TREE_CODE (TREE_OPERAND (yyvsp[-2].ttype, 0)) == STRING_CST)
		      || TREE_CODE (yyvsp[-2].ttype) == STRING_CST)
		    assemble_asm (yyvsp[-2].ttype);
		  else
		    error ("argument of `asm' is not a constant string"); ;}
    break;

  case 11:
#line 271 "c-parse.y"
    { pedantic = yyvsp[-1].itype; ;}
    break;

  case 12:
#line 276 "c-parse.y"
    { if (pedantic)
		    error ("ANSI C forbids data definition with no type or storage class");
		  else if (!flag_traditional)
		    warning ("data definition has no type or storage class"); 

		  current_declspecs = TREE_VALUE (declspec_stack);
		  prefix_attributes = TREE_PURPOSE (declspec_stack);
		  declspec_stack = TREE_CHAIN (declspec_stack);
		  resume_momentary (yyvsp[-2].itype); ;}
    break;

  case 13:
#line 286 "c-parse.y"
    { current_declspecs = TREE_VALUE (declspec_stack);
		  prefix_attributes = TREE_PURPOSE (declspec_stack);
		  declspec_stack = TREE_CHAIN (declspec_stack);
		  resume_momentary (yyvsp[-2].itype); ;}
    break;

  case 14:
#line 291 "c-parse.y"
    { current_declspecs = TREE_VALUE (declspec_stack);
		  prefix_attributes = TREE_PURPOSE (declspec_stack);
		  declspec_stack = TREE_CHAIN (declspec_stack);
		  resume_momentary (yyvsp[-2].itype);  ;}
    break;

  case 15:
#line 296 "c-parse.y"
    { pedwarn ("empty declaration"); ;}
    break;

  case 16:
#line 298 "c-parse.y"
    { shadow_tag (yyvsp[-1].ttype); ;}
    break;

  case 19:
#line 302 "c-parse.y"
    { if (pedantic)
		    pedwarn ("ANSI C does not allow extra `;' outside of a function"); ;}
    break;

  case 20:
#line 308 "c-parse.y"
    { if (! start_function (current_declspecs, yyvsp[0].ttype,
					prefix_attributes, NULL_TREE, 0))
		    YYERROR1;
		  reinit_parse_for_function (); ;}
    break;

  case 21:
#line 313 "c-parse.y"
    { store_parm_decls (); ;}
    break;

  case 22:
#line 315 "c-parse.y"
    { finish_function (0); 
		  current_declspecs = TREE_VALUE (declspec_stack);
		  prefix_attributes = TREE_PURPOSE (declspec_stack);
		  declspec_stack = TREE_CHAIN (declspec_stack);
		  resume_momentary (yyvsp[-5].itype); ;}
    break;

  case 23:
#line 321 "c-parse.y"
    { current_declspecs = TREE_VALUE (declspec_stack);
		  prefix_attributes = TREE_PURPOSE (declspec_stack);
		  declspec_stack = TREE_CHAIN (declspec_stack);
		  resume_momentary (yyvsp[-2].itype); ;}
    break;

  case 24:
#line 326 "c-parse.y"
    { if (! start_function (current_declspecs, yyvsp[0].ttype,
					prefix_attributes, NULL_TREE, 0))
		    YYERROR1;
		  reinit_parse_for_function (); ;}
    break;

  case 25:
#line 331 "c-parse.y"
    { store_parm_decls (); ;}
    break;

  case 26:
#line 333 "c-parse.y"
    { finish_function (0); 
		  current_declspecs = TREE_VALUE (declspec_stack);
		  prefix_attributes = TREE_PURPOSE (declspec_stack);
		  declspec_stack = TREE_CHAIN (declspec_stack);
		  resume_momentary (yyvsp[-5].itype); ;}
    break;

  case 27:
#line 339 "c-parse.y"
    { current_declspecs = TREE_VALUE (declspec_stack);
		  prefix_attributes = TREE_PURPOSE (declspec_stack);
		  declspec_stack = TREE_CHAIN (declspec_stack);
		  resume_momentary (yyvsp[-2].itype); ;}
    break;

  case 28:
#line 344 "c-parse.y"
    { if (! start_function (NULL_TREE, yyvsp[0].ttype,
					prefix_attributes, NULL_TREE, 0))
		    YYERROR1;
		  reinit_parse_for_function (); ;}
    break;

  case 29:
#line 349 "c-parse.y"
    { store_parm_decls (); ;}
    break;

  case 30:
#line 351 "c-parse.y"
    { finish_function (0); 
		  current_declspecs = TREE_VALUE (declspec_stack);
		  prefix_attributes = TREE_PURPOSE (declspec_stack);
		  declspec_stack = TREE_CHAIN (declspec_stack);
		  resume_momentary (yyvsp[-5].itype); ;}
    break;

  case 31:
#line 357 "c-parse.y"
    { current_declspecs = TREE_VALUE (declspec_stack);
		  prefix_attributes = TREE_PURPOSE (declspec_stack);
		  declspec_stack = TREE_CHAIN (declspec_stack);
		  resume_momentary (yyvsp[-2].itype); ;}
    break;

  case 34:
#line 369 "c-parse.y"
    { yyval.code = ADDR_EXPR; ;}
    break;

  case 35:
#line 371 "c-parse.y"
    { yyval.code = NEGATE_EXPR; ;}
    break;

  case 36:
#line 373 "c-parse.y"
    { yyval.code = CONVERT_EXPR; ;}
    break;

  case 37:
#line 375 "c-parse.y"
    { yyval.code = PREINCREMENT_EXPR; ;}
    break;

  case 38:
#line 377 "c-parse.y"
    { yyval.code = PREDECREMENT_EXPR; ;}
    break;

  case 39:
#line 379 "c-parse.y"
    { yyval.code = BIT_NOT_EXPR; ;}
    break;

  case 40:
#line 381 "c-parse.y"
    { yyval.code = TRUTH_NOT_EXPR; ;}
    break;

  case 41:
#line 385 "c-parse.y"
    { yyval.ttype = build_compound_expr (yyvsp[0].ttype); ;}
    break;

  case 42:
#line 390 "c-parse.y"
    { yyval.ttype = NULL_TREE; ;}
    break;

  case 44:
#line 396 "c-parse.y"
    { yyval.ttype = build_tree_list (NULL_TREE, yyvsp[0].ttype); ;}
    break;

  case 45:
#line 398 "c-parse.y"
    { chainon (yyvsp[-2].ttype, build_tree_list (NULL_TREE, yyvsp[0].ttype)); ;}
    break;

  case 47:
#line 404 "c-parse.y"
    { yyval.ttype = build_indirect_ref (yyvsp[0].ttype, "unary *"); ;}
    break;

  case 48:
#line 407 "c-parse.y"
    { yyval.ttype = yyvsp[0].ttype;
		  pedantic = yyvsp[-1].itype; ;}
    break;

  case 49:
#line 410 "c-parse.y"
    { yyval.ttype = build_unary_op (yyvsp[-1].code, yyvsp[0].ttype, 0);
		  overflow_warning (yyval.ttype); ;}
    break;

  case 50:
#line 414 "c-parse.y"
    { tree label = lookup_label (yyvsp[0].ttype);
		  if (pedantic)
		    pedwarn ("ANSI C forbids `&&'");
		  if (label == 0)
		    yyval.ttype = null_pointer_node;
		  else
		    {
		      TREE_USED (label) = 1;
		      yyval.ttype = build1 (ADDR_EXPR, ptr_type_node, label);
		      TREE_CONSTANT (yyval.ttype) = 1;
		    }
		;}
    break;

  case 51:
#line 442 "c-parse.y"
    { skip_evaluation--;
		  if (TREE_CODE (yyvsp[0].ttype) == COMPONENT_REF
		      && DECL_C_BIT_FIELD (TREE_OPERAND (yyvsp[0].ttype, 1)))
		    error ("`sizeof' applied to a bit-field");
		  yyval.ttype = c_sizeof (TREE_TYPE (yyvsp[0].ttype)); ;}
    break;

  case 52:
#line 448 "c-parse.y"
    { skip_evaluation--;
		  yyval.ttype = c_sizeof (groktypename (yyvsp[-1].ttype)); ;}
    break;

  case 53:
#line 451 "c-parse.y"
    { skip_evaluation--;
		  yyval.ttype = c_alignof_expr (yyvsp[0].ttype); ;}
    break;

  case 54:
#line 454 "c-parse.y"
    { skip_evaluation--;
		  yyval.ttype = c_alignof (groktypename (yyvsp[-1].ttype)); ;}
    break;

  case 55:
#line 457 "c-parse.y"
    { yyval.ttype = build_unary_op (REALPART_EXPR, yyvsp[0].ttype, 0); ;}
    break;

  case 56:
#line 459 "c-parse.y"
    { yyval.ttype = build_unary_op (IMAGPART_EXPR, yyvsp[0].ttype, 0); ;}
    break;

  case 57:
#line 463 "c-parse.y"
    { skip_evaluation++; ;}
    break;

  case 58:
#line 467 "c-parse.y"
    { skip_evaluation++; ;}
    break;

  case 60:
#line 473 "c-parse.y"
    { tree type = groktypename (yyvsp[-2].ttype);
		  yyval.ttype = build_c_cast (type, yyvsp[0].ttype); ;}
    break;

  case 61:
#line 476 "c-parse.y"
    { start_init (NULL_TREE, NULL, 0);
		  yyvsp[-2].ttype = groktypename (yyvsp[-2].ttype);
		  really_start_incremental_init (yyvsp[-2].ttype); ;}
    break;

  case 62:
#line 480 "c-parse.y"
    { char *name;
		  tree result = pop_init_level (0);
		  tree type = yyvsp[-5].ttype;
		  finish_init ();

		  if (pedantic && ! flag_isoc9x)
		    pedwarn ("ANSI C forbids constructor expressions");
		  if (TYPE_NAME (type) != 0)
		    {
		      if (TREE_CODE (TYPE_NAME (type)) == IDENTIFIER_NODE)
			name = IDENTIFIER_POINTER (TYPE_NAME (type));
		      else
			name = IDENTIFIER_POINTER (DECL_NAME (TYPE_NAME (type)));
		    }
		  else
		    name = "";
		  yyval.ttype = result;
		  if (TREE_CODE (type) == ARRAY_TYPE && TYPE_SIZE (type) == 0)
		    {
		      int failure = complete_array_type (type, yyval.ttype, 1);
		      if (failure)
			abort ();
		    }
		;}
    break;

  case 64:
#line 509 "c-parse.y"
    { yyval.ttype = parser_build_binary_op (yyvsp[-1].code, yyvsp[-2].ttype, yyvsp[0].ttype); ;}
    break;

  case 65:
#line 511 "c-parse.y"
    { yyval.ttype = parser_build_binary_op (yyvsp[-1].code, yyvsp[-2].ttype, yyvsp[0].ttype); ;}
    break;

  case 66:
#line 513 "c-parse.y"
    { yyval.ttype = parser_build_binary_op (yyvsp[-1].code, yyvsp[-2].ttype, yyvsp[0].ttype); ;}
    break;

  case 67:
#line 515 "c-parse.y"
    { yyval.ttype = parser_build_binary_op (yyvsp[-1].code, yyvsp[-2].ttype, yyvsp[0].ttype); ;}
    break;

  case 68:
#line 517 "c-parse.y"
    { yyval.ttype = parser_build_binary_op (yyvsp[-1].code, yyvsp[-2].ttype, yyvsp[0].ttype); ;}
    break;

  case 69:
#line 519 "c-parse.y"
    { yyval.ttype = parser_build_binary_op (yyvsp[-1].code, yyvsp[-2].ttype, yyvsp[0].ttype); ;}
    break;

  case 70:
#line 521 "c-parse.y"
    { yyval.ttype = parser_build_binary_op (yyvsp[-1].code, yyvsp[-2].ttype, yyvsp[0].ttype); ;}
    break;

  case 71:
#line 523 "c-parse.y"
    { yyval.ttype = parser_build_binary_op (yyvsp[-1].code, yyvsp[-2].ttype, yyvsp[0].ttype); ;}
    break;

  case 72:
#line 525 "c-parse.y"
    { yyval.ttype = parser_build_binary_op (yyvsp[-1].code, yyvsp[-2].ttype, yyvsp[0].ttype); ;}
    break;

  case 73:
#line 527 "c-parse.y"
    { yyval.ttype = parser_build_binary_op (yyvsp[-1].code, yyvsp[-2].ttype, yyvsp[0].ttype); ;}
    break;

  case 74:
#line 529 "c-parse.y"
    { yyval.ttype = parser_build_binary_op (yyvsp[-1].code, yyvsp[-2].ttype, yyvsp[0].ttype); ;}
    break;

  case 75:
#line 531 "c-parse.y"
    { yyval.ttype = parser_build_binary_op (yyvsp[-1].code, yyvsp[-2].ttype, yyvsp[0].ttype); ;}
    break;

  case 76:
#line 533 "c-parse.y"
    { yyvsp[-1].ttype = truthvalue_conversion (default_conversion (yyvsp[-1].ttype));
		  skip_evaluation += yyvsp[-1].ttype == boolean_false_node; ;}
    break;

  case 77:
#line 536 "c-parse.y"
    { skip_evaluation -= yyvsp[-3].ttype == boolean_false_node;
		  yyval.ttype = parser_build_binary_op (TRUTH_ANDIF_EXPR, yyvsp[-3].ttype, yyvsp[0].ttype); ;}
    break;

  case 78:
#line 539 "c-parse.y"
    { yyvsp[-1].ttype = truthvalue_conversion (default_conversion (yyvsp[-1].ttype));
		  skip_evaluation += yyvsp[-1].ttype == boolean_true_node; ;}
    break;

  case 79:
#line 542 "c-parse.y"
    { skip_evaluation -= yyvsp[-3].ttype == boolean_true_node;
		  yyval.ttype = parser_build_binary_op (TRUTH_ORIF_EXPR, yyvsp[-3].ttype, yyvsp[0].ttype); ;}
    break;

  case 80:
#line 545 "c-parse.y"
    { yyvsp[-1].ttype = truthvalue_conversion (default_conversion (yyvsp[-1].ttype));
		  skip_evaluation += yyvsp[-1].ttype == boolean_false_node; ;}
    break;

  case 81:
#line 548 "c-parse.y"
    { skip_evaluation += ((yyvsp[-4].ttype == boolean_true_node)
				      - (yyvsp[-4].ttype == boolean_false_node)); ;}
    break;

  case 82:
#line 551 "c-parse.y"
    { skip_evaluation -= yyvsp[-6].ttype == boolean_true_node;
		  yyval.ttype = build_conditional_expr (yyvsp[-6].ttype, yyvsp[-3].ttype, yyvsp[0].ttype); ;}
    break;

  case 83:
#line 554 "c-parse.y"
    { if (pedantic)
		    pedwarn ("ANSI C forbids omitting the middle term of a ?: expression");
		  /* Make sure first operand is calculated only once.  */
		  yyvsp[0].ttype = save_expr (yyvsp[-1].ttype);
		  yyvsp[-1].ttype = truthvalue_conversion (default_conversion (yyvsp[0].ttype));
		  skip_evaluation += yyvsp[-1].ttype == boolean_true_node; ;}
    break;

  case 84:
#line 561 "c-parse.y"
    { skip_evaluation -= yyvsp[-4].ttype == boolean_true_node;
		  yyval.ttype = build_conditional_expr (yyvsp[-4].ttype, yyvsp[-3].ttype, yyvsp[0].ttype); ;}
    break;

  case 85:
#line 564 "c-parse.y"
    { char class;
		  yyval.ttype = build_modify_expr (yyvsp[-2].ttype, NOP_EXPR, yyvsp[0].ttype);
		  class = TREE_CODE_CLASS (TREE_CODE (yyval.ttype));
		  if (class == 'e' || class == '1'
		      || class == '2' || class == '<')
		    C_SET_EXP_ORIGINAL_CODE (yyval.ttype, MODIFY_EXPR);
		;}
    break;

  case 86:
#line 572 "c-parse.y"
    { char class;
		  yyval.ttype = build_modify_expr (yyvsp[-2].ttype, yyvsp[-1].code, yyvsp[0].ttype);
		  /* This inhibits warnings in truthvalue_conversion.  */
		  class = TREE_CODE_CLASS (TREE_CODE (yyval.ttype));
		  if (class == 'e' || class == '1'
		      || class == '2' || class == '<')
		    C_SET_EXP_ORIGINAL_CODE (yyval.ttype, ERROR_MARK);
		;}
    break;

  case 87:
#line 584 "c-parse.y"
    {
		  yyval.ttype = lastiddecl;
		  if (!yyval.ttype || yyval.ttype == error_mark_node)
		    {
		      if (yychar == YYEMPTY)
			yychar = YYLEX;
		      if (yychar == '(')
			{
			    {
			      /* Ordinary implicit function declaration.  */
			      yyval.ttype = implicitly_declare (yyvsp[0].ttype);
			      assemble_external (yyval.ttype);
			      TREE_USED (yyval.ttype) = 1;
			    }
			}
		      else if (current_function_decl == 0)
			{
			  error ("`%s' undeclared here (not in a function)",
				 IDENTIFIER_POINTER (yyvsp[0].ttype));
			  yyval.ttype = error_mark_node;
			}
		      else
			{
			    {
			      if (IDENTIFIER_GLOBAL_VALUE (yyvsp[0].ttype) != error_mark_node
				  || IDENTIFIER_ERROR_LOCUS (yyvsp[0].ttype) != current_function_decl)
				{
				  error ("`%s' undeclared (first use in this function)",
					 IDENTIFIER_POINTER (yyvsp[0].ttype));

				  if (! undeclared_variable_notice)
				    {
				      error ("(Each undeclared identifier is reported only once");
				      error ("for each function it appears in.)");
				      undeclared_variable_notice = 1;
				    }
				}
			      yyval.ttype = error_mark_node;
			      /* Prevent repeated error messages.  */
			      IDENTIFIER_GLOBAL_VALUE (yyvsp[0].ttype) = error_mark_node;
			      IDENTIFIER_ERROR_LOCUS (yyvsp[0].ttype) = current_function_decl;
			    }
			}
		    }
		  else if (TREE_TYPE (yyval.ttype) == error_mark_node)
		    yyval.ttype = error_mark_node;
		  else if (C_DECL_ANTICIPATED (yyval.ttype))
		    {
		      /* The first time we see a build-in function used,
			 if it has not been declared.  */
		      C_DECL_ANTICIPATED (yyval.ttype) = 0;
		      if (yychar == YYEMPTY)
			yychar = YYLEX;
		      if (yychar == '(')
			{
			  /* Omit the implicit declaration we
			     would ordinarily do, so we don't lose
			     the actual built in type.
			     But print a diagnostic for the mismatch.  */
			    if (TREE_CODE (yyval.ttype) != FUNCTION_DECL)
			      error ("`%s' implicitly declared as function",
				     IDENTIFIER_POINTER (DECL_NAME (yyval.ttype)));
			  else if ((TYPE_MODE (TREE_TYPE (TREE_TYPE (yyval.ttype)))
				    != TYPE_MODE (integer_type_node))
				   && (TREE_TYPE (TREE_TYPE (yyval.ttype))
				       != void_type_node))
			    pedwarn ("type mismatch in implicit declaration for built-in function `%s'",
				     IDENTIFIER_POINTER (DECL_NAME (yyval.ttype)));
			  /* If it really returns void, change that to int.  */
			  if (TREE_TYPE (TREE_TYPE (yyval.ttype)) == void_type_node)
			    TREE_TYPE (yyval.ttype)
			      = build_function_type (integer_type_node,
						     TYPE_ARG_TYPES (TREE_TYPE (yyval.ttype)));
			}
		      else
			pedwarn ("built-in function `%s' used without declaration",
				 IDENTIFIER_POINTER (DECL_NAME (yyval.ttype)));

		      /* Do what we would ordinarily do when a fn is used.  */
		      assemble_external (yyval.ttype);
		      TREE_USED (yyval.ttype) = 1;
		    }
		  else
		    {
		      assemble_external (yyval.ttype);
		      TREE_USED (yyval.ttype) = 1;
		    }

		  if (TREE_CODE (yyval.ttype) == CONST_DECL)
		    {
		      yyval.ttype = DECL_INITIAL (yyval.ttype);
		      /* This is to prevent an enum whose value is 0
			 from being considered a null pointer constant.  */
		      yyval.ttype = build1 (NOP_EXPR, TREE_TYPE (yyval.ttype), yyval.ttype);
		      TREE_CONSTANT (yyval.ttype) = 1;
		    }
		;}
    break;

  case 89:
#line 683 "c-parse.y"
    { yyval.ttype = combine_strings (yyvsp[0].ttype); ;}
    break;

  case 90:
#line 685 "c-parse.y"
    { char class = TREE_CODE_CLASS (TREE_CODE (yyvsp[-1].ttype));
		  if (class == 'e' || class == '1'
		      || class == '2' || class == '<')
		    C_SET_EXP_ORIGINAL_CODE (yyvsp[-1].ttype, ERROR_MARK);
		  yyval.ttype = yyvsp[-1].ttype; ;}
    break;

  case 91:
#line 691 "c-parse.y"
    { yyval.ttype = error_mark_node; ;}
    break;

  case 92:
#line 693 "c-parse.y"
    { if (current_function_decl == 0)
		    {
		      error ("braced-group within expression allowed only inside a function");
		      YYERROR;
		    }
		  /* We must force a BLOCK for this level
		     so that, if it is not expanded later,
		     there is a way to turn off the entire subtree of blocks
		     that are contained in it.  */
		  keep_next_level ();
		  push_iterator_stack ();
		  push_label_level ();
		  yyval.ttype = expand_start_stmt_expr (); ;}
    break;

  case 93:
#line 707 "c-parse.y"
    { tree rtl_exp;
		  if (pedantic)
		    pedwarn ("ANSI C forbids braced-groups within expressions");
		  pop_iterator_stack ();
		  pop_label_level ();
		  rtl_exp = expand_end_stmt_expr (yyvsp[-2].ttype);
		  /* The statements have side effects, so the group does.  */
		  TREE_SIDE_EFFECTS (rtl_exp) = 1;

		  if (TREE_CODE (yyvsp[-1].ttype) == BLOCK)
		    {
		      /* Make a BIND_EXPR for the BLOCK already made.  */
		      yyval.ttype = build (BIND_EXPR, TREE_TYPE (rtl_exp),
				  NULL_TREE, rtl_exp, yyvsp[-1].ttype);
		      /* Remove the block from the tree at this point.
			 It gets put back at the proper place
			 when the BIND_EXPR is expanded.  */
		      delete_block (yyvsp[-1].ttype);
		    }
		  else
		    yyval.ttype = yyvsp[-1].ttype;
		;}
    break;

  case 94:
#line 730 "c-parse.y"
    { yyval.ttype = build_function_call (yyvsp[-3].ttype, yyvsp[-1].ttype); ;}
    break;

  case 95:
#line 732 "c-parse.y"
    { yyval.ttype = build_array_ref (yyvsp[-3].ttype, yyvsp[-1].ttype); ;}
    break;

  case 96:
#line 734 "c-parse.y"
    {
		    yyval.ttype = build_component_ref (yyvsp[-2].ttype, yyvsp[0].ttype);
		;}
    break;

  case 97:
#line 738 "c-parse.y"
    {
                  tree expr = build_indirect_ref (yyvsp[-2].ttype, "->");

                    yyval.ttype = build_component_ref (expr, yyvsp[0].ttype);
		;}
    break;

  case 98:
#line 744 "c-parse.y"
    { yyval.ttype = build_unary_op (POSTINCREMENT_EXPR, yyvsp[-1].ttype, 0); ;}
    break;

  case 99:
#line 746 "c-parse.y"
    { yyval.ttype = build_unary_op (POSTDECREMENT_EXPR, yyvsp[-1].ttype, 0); ;}
    break;

  case 101:
#line 753 "c-parse.y"
    { yyval.ttype = chainon (yyvsp[-1].ttype, yyvsp[0].ttype); ;}
    break;

  case 104:
#line 762 "c-parse.y"
    { c_mark_varargs ();
		  if (pedantic)
		    pedwarn ("ANSI C does not permit use of `varargs.h'"); ;}
    break;

  case 105:
#line 772 "c-parse.y"
    { ;}
    break;

  case 110:
#line 788 "c-parse.y"
    { current_declspecs = TREE_VALUE (declspec_stack);
		  prefix_attributes = TREE_PURPOSE (declspec_stack);
		  declspec_stack = TREE_CHAIN (declspec_stack);
		  resume_momentary (yyvsp[-2].itype); ;}
    break;

  case 111:
#line 793 "c-parse.y"
    { current_declspecs = TREE_VALUE (declspec_stack);	
		  prefix_attributes = TREE_PURPOSE (declspec_stack);
		  declspec_stack = TREE_CHAIN (declspec_stack);
		  resume_momentary (yyvsp[-2].itype); ;}
    break;

  case 112:
#line 798 "c-parse.y"
    { shadow_tag_warned (yyvsp[-1].ttype, 1);
		  pedwarn ("empty declaration"); ;}
    break;

  case 113:
#line 801 "c-parse.y"
    { pedwarn ("empty declaration"); ;}
    break;

  case 114:
#line 810 "c-parse.y"
    { ;}
    break;

  case 119:
#line 825 "c-parse.y"
    { yyval.itype = suspend_momentary ();
		  pending_xref_error ();
		  declspec_stack = tree_cons (prefix_attributes,
					      current_declspecs,
					      declspec_stack);
		  split_specs_attrs (yyvsp[0].ttype,
				     &current_declspecs, &prefix_attributes); ;}
    break;

  case 120:
#line 836 "c-parse.y"
    { prefix_attributes = chainon (prefix_attributes, yyvsp[0].ttype); ;}
    break;

  case 121:
#line 841 "c-parse.y"
    { current_declspecs = TREE_VALUE (declspec_stack);
		  prefix_attributes = TREE_PURPOSE (declspec_stack);
		  declspec_stack = TREE_CHAIN (declspec_stack);
		  resume_momentary (yyvsp[-2].itype); ;}
    break;

  case 122:
#line 846 "c-parse.y"
    { current_declspecs = TREE_VALUE (declspec_stack);
		  prefix_attributes = TREE_PURPOSE (declspec_stack);
		  declspec_stack = TREE_CHAIN (declspec_stack);
		  resume_momentary (yyvsp[-2].itype); ;}
    break;

  case 123:
#line 851 "c-parse.y"
    { current_declspecs = TREE_VALUE (declspec_stack);
		  prefix_attributes = TREE_PURPOSE (declspec_stack);
		  declspec_stack = TREE_CHAIN (declspec_stack);
		  resume_momentary (yyvsp[-1].itype); ;}
    break;

  case 124:
#line 856 "c-parse.y"
    { current_declspecs = TREE_VALUE (declspec_stack);
		  prefix_attributes = TREE_PURPOSE (declspec_stack);
		  declspec_stack = TREE_CHAIN (declspec_stack);
		  resume_momentary (yyvsp[-1].itype); ;}
    break;

  case 125:
#line 861 "c-parse.y"
    { shadow_tag (yyvsp[-1].ttype); ;}
    break;

  case 126:
#line 863 "c-parse.y"
    { pedwarn ("empty declaration"); ;}
    break;

  case 127:
#line 865 "c-parse.y"
    { pedantic = yyvsp[-1].itype; ;}
    break;

  case 128:
#line 875 "c-parse.y"
    { yyval.ttype = tree_cons (NULL_TREE, yyvsp[-1].ttype, yyvsp[0].ttype); ;}
    break;

  case 129:
#line 877 "c-parse.y"
    { yyval.ttype = chainon (yyvsp[0].ttype, tree_cons (NULL_TREE, yyvsp[-1].ttype, yyvsp[-2].ttype)); ;}
    break;

  case 130:
#line 881 "c-parse.y"
    { yyval.ttype = NULL_TREE; ;}
    break;

  case 131:
#line 883 "c-parse.y"
    { yyval.ttype = tree_cons (NULL_TREE, yyvsp[0].ttype, yyvsp[-1].ttype); ;}
    break;

  case 132:
#line 885 "c-parse.y"
    { if (extra_warnings)
		    warning ("`%s' is not at beginning of declaration",
			     IDENTIFIER_POINTER (yyvsp[0].ttype));
		  yyval.ttype = tree_cons (NULL_TREE, yyvsp[0].ttype, yyvsp[-1].ttype); ;}
    break;

  case 133:
#line 890 "c-parse.y"
    { yyval.ttype = tree_cons (yyvsp[0].ttype, NULL_TREE, yyvsp[-1].ttype); ;}
    break;

  case 134:
#line 895 "c-parse.y"
    { yyval.ttype = tree_cons (NULL_TREE, yyvsp[-1].ttype, yyvsp[0].ttype); ;}
    break;

  case 135:
#line 897 "c-parse.y"
    { yyval.ttype = chainon (yyvsp[0].ttype, tree_cons (NULL_TREE, yyvsp[-1].ttype, yyvsp[-2].ttype)); ;}
    break;

  case 136:
#line 902 "c-parse.y"
    { yyval.ttype = NULL_TREE; ;}
    break;

  case 137:
#line 904 "c-parse.y"
    { yyval.ttype = tree_cons (NULL_TREE, yyvsp[0].ttype, yyvsp[-1].ttype); ;}
    break;

  case 138:
#line 906 "c-parse.y"
    { if (extra_warnings)
		    warning ("`%s' is not at beginning of declaration",
			     IDENTIFIER_POINTER (yyvsp[0].ttype));
		  yyval.ttype = tree_cons (NULL_TREE, yyvsp[0].ttype, yyvsp[-1].ttype); ;}
    break;

  case 139:
#line 919 "c-parse.y"
    { yyval.ttype = yyvsp[0].ttype; ;}
    break;

  case 140:
#line 921 "c-parse.y"
    { yyval.ttype = tree_cons (yyvsp[0].ttype, NULL_TREE, NULL_TREE); ;}
    break;

  case 141:
#line 923 "c-parse.y"
    { yyval.ttype = chainon (yyvsp[0].ttype, yyvsp[-1].ttype); ;}
    break;

  case 142:
#line 925 "c-parse.y"
    { yyval.ttype = tree_cons (yyvsp[0].ttype, NULL_TREE, yyvsp[-1].ttype); ;}
    break;

  case 143:
#line 930 "c-parse.y"
    { yyval.ttype = tree_cons (NULL_TREE, yyvsp[0].ttype, NULL_TREE);
		  TREE_STATIC (yyval.ttype) = 1; ;}
    break;

  case 144:
#line 933 "c-parse.y"
    { yyval.ttype = tree_cons (NULL_TREE, yyvsp[0].ttype, NULL_TREE); ;}
    break;

  case 145:
#line 935 "c-parse.y"
    { yyval.ttype = tree_cons (NULL_TREE, yyvsp[0].ttype, yyvsp[-1].ttype);
		  TREE_STATIC (yyval.ttype) = 1; ;}
    break;

  case 146:
#line 938 "c-parse.y"
    { if (extra_warnings && TREE_STATIC (yyvsp[-1].ttype))
		    warning ("`%s' is not at beginning of declaration",
			     IDENTIFIER_POINTER (yyvsp[0].ttype));
		  yyval.ttype = tree_cons (NULL_TREE, yyvsp[0].ttype, yyvsp[-1].ttype);
		  TREE_STATIC (yyval.ttype) = TREE_STATIC (yyvsp[-1].ttype); ;}
    break;

  case 147:
#line 952 "c-parse.y"
    { yyval.ttype = tree_cons (NULL_TREE, yyvsp[-1].ttype, yyvsp[0].ttype); ;}
    break;

  case 148:
#line 954 "c-parse.y"
    { yyval.ttype = chainon (yyvsp[0].ttype, tree_cons (NULL_TREE, yyvsp[-1].ttype, yyvsp[-2].ttype)); ;}
    break;

  case 149:
#line 958 "c-parse.y"
    { yyval.ttype = NULL_TREE; ;}
    break;

  case 150:
#line 960 "c-parse.y"
    { yyval.ttype = tree_cons (NULL_TREE, yyvsp[0].ttype, yyvsp[-1].ttype); ;}
    break;

  case 153:
#line 970 "c-parse.y"
    { /* For a typedef name, record the meaning, not the name.
		     In case of `foo foo, bar;'.  */
		  yyval.ttype = lookup_name (yyvsp[0].ttype); ;}
    break;

  case 154:
#line 974 "c-parse.y"
    { yyval.ttype = TREE_TYPE (yyvsp[-1].ttype); ;}
    break;

  case 155:
#line 976 "c-parse.y"
    { yyval.ttype = groktypename (yyvsp[-1].ttype); ;}
    break;

  case 163:
#line 998 "c-parse.y"
    { yyval.ttype = NULL_TREE; ;}
    break;

  case 164:
#line 1000 "c-parse.y"
    { if (TREE_CHAIN (yyvsp[-1].ttype)) yyvsp[-1].ttype = combine_strings (yyvsp[-1].ttype);
		  yyval.ttype = yyvsp[-1].ttype;
		;}
    break;

  case 165:
#line 1007 "c-parse.y"
    { yyval.ttype = start_decl (yyvsp[-3].ttype, current_declspecs, 1,
					  yyvsp[-1].ttype, prefix_attributes);
		  start_init (yyval.ttype, yyvsp[-2].ttype, global_bindings_p ()); ;}
    break;

  case 166:
#line 1012 "c-parse.y"
    { finish_init ();
		  finish_decl (yyvsp[-1].ttype, yyvsp[0].ttype, yyvsp[-4].ttype); ;}
    break;

  case 167:
#line 1015 "c-parse.y"
    { tree d = start_decl (yyvsp[-2].ttype, current_declspecs, 0,
				       yyvsp[0].ttype, prefix_attributes);
		  finish_decl (d, NULL_TREE, yyvsp[-1].ttype); 
                ;}
    break;

  case 168:
#line 1023 "c-parse.y"
    { yyval.ttype = start_decl (yyvsp[-3].ttype, current_declspecs, 1,
					  yyvsp[-1].ttype, prefix_attributes);
		  start_init (yyval.ttype, yyvsp[-2].ttype, global_bindings_p ()); ;}
    break;

  case 169:
#line 1028 "c-parse.y"
    { finish_init ();
		  decl_attributes (yyvsp[-1].ttype, yyvsp[-3].ttype, prefix_attributes);
		  finish_decl (yyvsp[-1].ttype, yyvsp[0].ttype, yyvsp[-4].ttype); ;}
    break;

  case 170:
#line 1032 "c-parse.y"
    { tree d = start_decl (yyvsp[-2].ttype, current_declspecs, 0,
				       yyvsp[0].ttype, prefix_attributes);
		  finish_decl (d, NULL_TREE, yyvsp[-1].ttype); ;}
    break;

  case 171:
#line 1040 "c-parse.y"
    { yyval.ttype = NULL_TREE; ;}
    break;

  case 172:
#line 1042 "c-parse.y"
    { yyval.ttype = yyvsp[0].ttype; ;}
    break;

  case 173:
#line 1047 "c-parse.y"
    { yyval.ttype = yyvsp[0].ttype; ;}
    break;

  case 174:
#line 1049 "c-parse.y"
    { yyval.ttype = chainon (yyvsp[-1].ttype, yyvsp[0].ttype); ;}
    break;

  case 175:
#line 1054 "c-parse.y"
    { yyval.ttype = yyvsp[-2].ttype; ;}
    break;

  case 176:
#line 1059 "c-parse.y"
    { yyval.ttype = yyvsp[0].ttype; ;}
    break;

  case 177:
#line 1061 "c-parse.y"
    { yyval.ttype = chainon (yyvsp[-2].ttype, yyvsp[0].ttype); ;}
    break;

  case 178:
#line 1066 "c-parse.y"
    { yyval.ttype = NULL_TREE; ;}
    break;

  case 179:
#line 1068 "c-parse.y"
    { yyval.ttype = build_tree_list (yyvsp[0].ttype, NULL_TREE); ;}
    break;

  case 180:
#line 1070 "c-parse.y"
    { yyval.ttype = build_tree_list (yyvsp[-3].ttype, build_tree_list (NULL_TREE, yyvsp[-1].ttype)); ;}
    break;

  case 181:
#line 1072 "c-parse.y"
    { yyval.ttype = build_tree_list (yyvsp[-5].ttype, tree_cons (NULL_TREE, yyvsp[-3].ttype, yyvsp[-1].ttype)); ;}
    break;

  case 182:
#line 1074 "c-parse.y"
    { yyval.ttype = build_tree_list (yyvsp[-3].ttype, yyvsp[-1].ttype); ;}
    break;

  case 188:
#line 1092 "c-parse.y"
    { really_start_incremental_init (NULL_TREE);
		  /* Note that the call to clear_momentary
		     is in process_init_element.  */
		  push_momentary (); ;}
    break;

  case 189:
#line 1097 "c-parse.y"
    { yyval.ttype = pop_init_level (0);
		  if (yyval.ttype == error_mark_node
		      && ! (yychar == STRING || yychar == CONSTANT))
		    pop_momentary ();
		  else
		    pop_momentary_nofree (); ;}
    break;

  case 190:
#line 1105 "c-parse.y"
    { yyval.ttype = error_mark_node; ;}
    break;

  case 191:
#line 1111 "c-parse.y"
    { if (pedantic)
		    pedwarn ("ANSI C forbids empty initializer braces"); ;}
    break;

  case 197:
#line 1127 "c-parse.y"
    { set_init_label (yyvsp[-1].ttype); ;}
    break;

  case 200:
#line 1134 "c-parse.y"
    { push_init_level (0); ;}
    break;

  case 201:
#line 1136 "c-parse.y"
    { process_init_element (pop_init_level (0)); ;}
    break;

  case 202:
#line 1138 "c-parse.y"
    { process_init_element (yyvsp[0].ttype); ;}
    break;

  case 206:
#line 1149 "c-parse.y"
    { set_init_label (yyvsp[0].ttype); ;}
    break;

  case 207:
#line 1154 "c-parse.y"
    { set_init_index (yyvsp[-3].ttype, yyvsp[-1].ttype); ;}
    break;

  case 208:
#line 1156 "c-parse.y"
    { set_init_index (yyvsp[-1].ttype, NULL_TREE); ;}
    break;

  case 209:
#line 1161 "c-parse.y"
    { push_c_function_context ();
		  if (! start_function (current_declspecs, yyvsp[0].ttype,
					prefix_attributes, NULL_TREE, 1))
		    {
		      pop_c_function_context ();
		      YYERROR1;
		    }
		  reinit_parse_for_function (); ;}
    break;

  case 210:
#line 1170 "c-parse.y"
    { store_parm_decls (); ;}
    break;

  case 211:
#line 1178 "c-parse.y"
    { finish_function (1);
		  pop_c_function_context (); ;}
    break;

  case 212:
#line 1184 "c-parse.y"
    { push_c_function_context ();
		  if (! start_function (current_declspecs, yyvsp[0].ttype,
					prefix_attributes, NULL_TREE, 1))
		    {
		      pop_c_function_context ();
		      YYERROR1;
		    }
		  reinit_parse_for_function (); ;}
    break;

  case 213:
#line 1193 "c-parse.y"
    { store_parm_decls (); ;}
    break;

  case 214:
#line 1201 "c-parse.y"
    { finish_function (1);
		  pop_c_function_context (); ;}
    break;

  case 217:
#line 1217 "c-parse.y"
    { yyval.ttype = yyvsp[-1].ttype; ;}
    break;

  case 218:
#line 1219 "c-parse.y"
    { yyval.ttype = build_nt (CALL_EXPR, yyvsp[-2].ttype, yyvsp[0].ttype, NULL_TREE); ;}
    break;

  case 219:
#line 1224 "c-parse.y"
    { yyval.ttype = build_nt (ARRAY_REF, yyvsp[-3].ttype, yyvsp[-1].ttype); ;}
    break;

  case 220:
#line 1226 "c-parse.y"
    { yyval.ttype = build_nt (ARRAY_REF, yyvsp[-2].ttype, NULL_TREE); ;}
    break;

  case 221:
#line 1228 "c-parse.y"
    { yyval.ttype = make_pointer_declarator (yyvsp[-1].ttype, yyvsp[0].ttype); ;}
    break;

  case 222:
#line 1235 "c-parse.y"
    { yyval.ttype = yyvsp[0].ttype; ;}
    break;

  case 224:
#line 1246 "c-parse.y"
    { yyval.ttype = build_nt (CALL_EXPR, yyvsp[-2].ttype, yyvsp[0].ttype, NULL_TREE); ;}
    break;

  case 225:
#line 1251 "c-parse.y"
    { yyval.ttype = build_nt (ARRAY_REF, yyvsp[-3].ttype, NULL_TREE);
		  if (! flag_isoc9x)
		    error ("`[*]' in parameter declaration only allowed in ISO C 9x");
		;}
    break;

  case 226:
#line 1256 "c-parse.y"
    { yyval.ttype = build_nt (ARRAY_REF, yyvsp[-3].ttype, yyvsp[-1].ttype); ;}
    break;

  case 227:
#line 1258 "c-parse.y"
    { yyval.ttype = build_nt (ARRAY_REF, yyvsp[-2].ttype, NULL_TREE); ;}
    break;

  case 228:
#line 1260 "c-parse.y"
    { yyval.ttype = make_pointer_declarator (yyvsp[-1].ttype, yyvsp[0].ttype); ;}
    break;

  case 229:
#line 1267 "c-parse.y"
    { yyval.ttype = yyvsp[0].ttype; ;}
    break;

  case 231:
#line 1276 "c-parse.y"
    { yyval.ttype = build_nt (CALL_EXPR, yyvsp[-2].ttype, yyvsp[0].ttype, NULL_TREE); ;}
    break;

  case 232:
#line 1281 "c-parse.y"
    { yyval.ttype = yyvsp[-1].ttype; ;}
    break;

  case 233:
#line 1283 "c-parse.y"
    { yyval.ttype = make_pointer_declarator (yyvsp[-1].ttype, yyvsp[0].ttype); ;}
    break;

  case 234:
#line 1285 "c-parse.y"
    { yyval.ttype = build_nt (ARRAY_REF, yyvsp[-3].ttype, NULL_TREE);
		  if (! flag_isoc9x)
		    error ("`[*]' in parameter declaration only allowed in ISO C 9x");
		;}
    break;

  case 235:
#line 1290 "c-parse.y"
    { yyval.ttype = build_nt (ARRAY_REF, yyvsp[-3].ttype, yyvsp[-1].ttype); ;}
    break;

  case 236:
#line 1292 "c-parse.y"
    { yyval.ttype = build_nt (ARRAY_REF, yyvsp[-2].ttype, NULL_TREE); ;}
    break;

  case 237:
#line 1299 "c-parse.y"
    { yyval.ttype = yyvsp[0].ttype; ;}
    break;

  case 239:
#line 1305 "c-parse.y"
    { yyval.ttype = NULL_TREE; ;}
    break;

  case 240:
#line 1307 "c-parse.y"
    { yyval.ttype = yyvsp[0].ttype; ;}
    break;

  case 241:
#line 1312 "c-parse.y"
    { yyval.ttype = NULL_TREE; ;}
    break;

  case 242:
#line 1314 "c-parse.y"
    { yyval.ttype = yyvsp[0].ttype; ;}
    break;

  case 243:
#line 1319 "c-parse.y"
    { yyval.ttype = NULL_TREE; ;}
    break;

  case 244:
#line 1321 "c-parse.y"
    { yyval.ttype = yyvsp[0].ttype; ;}
    break;

  case 245:
#line 1326 "c-parse.y"
    { yyval.ttype = start_struct (RECORD_TYPE, yyvsp[-1].ttype);
		  /* Start scope of tag before parsing components.  */
		;}
    break;

  case 246:
#line 1330 "c-parse.y"
    { yyval.ttype = finish_struct (yyvsp[-3].ttype, yyvsp[-2].ttype, chainon (yyvsp[-6].ttype, yyvsp[0].ttype)); ;}
    break;

  case 247:
#line 1332 "c-parse.y"
    { yyval.ttype = finish_struct (start_struct (RECORD_TYPE, NULL_TREE),
				      yyvsp[-2].ttype, chainon (yyvsp[-4].ttype, yyvsp[0].ttype));
		;}
    break;

  case 248:
#line 1336 "c-parse.y"
    { yyval.ttype = xref_tag (RECORD_TYPE, yyvsp[0].ttype); ;}
    break;

  case 249:
#line 1338 "c-parse.y"
    { yyval.ttype = start_struct (UNION_TYPE, yyvsp[-1].ttype); ;}
    break;

  case 250:
#line 1340 "c-parse.y"
    { yyval.ttype = finish_struct (yyvsp[-3].ttype, yyvsp[-2].ttype, chainon (yyvsp[-6].ttype, yyvsp[0].ttype)); ;}
    break;

  case 251:
#line 1342 "c-parse.y"
    { yyval.ttype = finish_struct (start_struct (UNION_TYPE, NULL_TREE),
				      yyvsp[-2].ttype, chainon (yyvsp[-4].ttype, yyvsp[0].ttype));
		;}
    break;

  case 252:
#line 1346 "c-parse.y"
    { yyval.ttype = xref_tag (UNION_TYPE, yyvsp[0].ttype); ;}
    break;

  case 253:
#line 1348 "c-parse.y"
    { yyvsp[0].itype = suspend_momentary ();
		  yyval.ttype = start_enum (yyvsp[-1].ttype); ;}
    break;

  case 254:
#line 1351 "c-parse.y"
    { yyval.ttype= finish_enum (yyvsp[-4].ttype, nreverse (yyvsp[-3].ttype), chainon (yyvsp[-7].ttype, yyvsp[0].ttype));
		  resume_momentary (yyvsp[-5].itype); ;}
    break;

  case 255:
#line 1354 "c-parse.y"
    { yyvsp[0].itype = suspend_momentary ();
		  yyval.ttype = start_enum (NULL_TREE); ;}
    break;

  case 256:
#line 1357 "c-parse.y"
    { yyval.ttype= finish_enum (yyvsp[-4].ttype, nreverse (yyvsp[-3].ttype), chainon (yyvsp[-6].ttype, yyvsp[0].ttype));
		  resume_momentary (yyvsp[-5].itype); ;}
    break;

  case 257:
#line 1360 "c-parse.y"
    { yyval.ttype = xref_tag (ENUMERAL_TYPE, yyvsp[0].ttype); ;}
    break;

  case 261:
#line 1371 "c-parse.y"
    { if (pedantic && ! flag_isoc9x)
		    pedwarn ("comma at end of enumerator list"); ;}
    break;

  case 262:
#line 1377 "c-parse.y"
    { yyval.ttype = yyvsp[0].ttype; ;}
    break;

  case 263:
#line 1379 "c-parse.y"
    { yyval.ttype = chainon (yyvsp[-1].ttype, yyvsp[0].ttype);
		  pedwarn ("no semicolon at end of struct or union"); ;}
    break;

  case 264:
#line 1384 "c-parse.y"
    { yyval.ttype = NULL_TREE; ;}
    break;

  case 265:
#line 1386 "c-parse.y"
    { yyval.ttype = chainon (yyvsp[-2].ttype, yyvsp[-1].ttype); ;}
    break;

  case 266:
#line 1388 "c-parse.y"
    { if (pedantic)
		    pedwarn ("extra semicolon in struct or union specified"); ;}
    break;

  case 267:
#line 1403 "c-parse.y"
    { yyval.ttype = yyvsp[0].ttype;
		  current_declspecs = TREE_VALUE (declspec_stack);
		  prefix_attributes = TREE_PURPOSE (declspec_stack);
		  declspec_stack = TREE_CHAIN (declspec_stack);
		  resume_momentary (yyvsp[-1].itype); ;}
    break;

  case 268:
#line 1409 "c-parse.y"
    { /* frank-dev: an unnamed struct or union without a tag is a
		     member of its own, whose fields are found through it (C11,
		     and gcc 3's extension); lookup_field knows such members */
		  tree spec, type = NULL_TREE;
		  for (spec = yyvsp[0].ttype; spec; spec = TREE_CHAIN (spec))
		    if (TREE_CODE (TREE_VALUE (spec)) == RECORD_TYPE
			|| TREE_CODE (TREE_VALUE (spec)) == UNION_TYPE)
		      type = TREE_VALUE (spec);
		  if (type != NULL_TREE && TYPE_NAME (type) == NULL_TREE)
		    {
		      if (pedantic)
			pedwarn ("ANSI C forbids unnamed structs and unions as members");
		      yyval.ttype = grokfield (input_filename, lineno, NULL_TREE, yyvsp[0].ttype, NULL_TREE);
		    }
		  else
		    {
		      if (pedantic)
			pedwarn ("ANSI C forbids member declarations with no members");
		      shadow_tag(yyvsp[0].ttype);
		      yyval.ttype = NULL_TREE;
		    }
		;}
    break;

  case 269:
#line 1432 "c-parse.y"
    { yyval.ttype = yyvsp[0].ttype;
		  current_declspecs = TREE_VALUE (declspec_stack);
		  prefix_attributes = TREE_PURPOSE (declspec_stack);
		  declspec_stack = TREE_CHAIN (declspec_stack);
		  resume_momentary (yyvsp[-1].itype); ;}
    break;

  case 270:
#line 1438 "c-parse.y"
    { if (pedantic)
		    pedwarn ("ANSI C forbids member declarations with no members");
		  shadow_tag(yyvsp[0].ttype);
		  yyval.ttype = NULL_TREE; ;}
    break;

  case 271:
#line 1443 "c-parse.y"
    { yyval.ttype = NULL_TREE; ;}
    break;

  case 272:
#line 1445 "c-parse.y"
    { yyval.ttype = yyvsp[0].ttype;
		  pedantic = yyvsp[-1].itype; ;}
    break;

  case 274:
#line 1452 "c-parse.y"
    { yyval.ttype = chainon (yyvsp[-2].ttype, yyvsp[0].ttype); ;}
    break;

  case 275:
#line 1457 "c-parse.y"
    { yyval.ttype = grokfield (yyvsp[-3].filename, yyvsp[-2].lineno, yyvsp[-1].ttype, current_declspecs, NULL_TREE);
		  decl_attributes (yyval.ttype, yyvsp[0].ttype, prefix_attributes); ;}
    break;

  case 276:
#line 1461 "c-parse.y"
    { yyval.ttype = grokfield (yyvsp[-5].filename, yyvsp[-4].lineno, yyvsp[-3].ttype, current_declspecs, yyvsp[-1].ttype);
		  decl_attributes (yyval.ttype, yyvsp[0].ttype, prefix_attributes); ;}
    break;

  case 277:
#line 1464 "c-parse.y"
    { yyval.ttype = grokfield (yyvsp[-4].filename, yyvsp[-3].lineno, NULL_TREE, current_declspecs, yyvsp[-1].ttype);
		  decl_attributes (yyval.ttype, yyvsp[0].ttype, prefix_attributes); ;}
    break;

  case 279:
#line 1476 "c-parse.y"
    { if (yyvsp[-2].ttype == error_mark_node)
		    yyval.ttype = yyvsp[-2].ttype;
		  else
		    yyval.ttype = chainon (yyvsp[0].ttype, yyvsp[-2].ttype); ;}
    break;

  case 280:
#line 1481 "c-parse.y"
    { yyval.ttype = error_mark_node; ;}
    break;

  case 281:
#line 1487 "c-parse.y"
    { yyval.ttype = build_enumerator (yyvsp[0].ttype, NULL_TREE); ;}
    break;

  case 282:
#line 1489 "c-parse.y"
    { yyval.ttype = build_enumerator (yyvsp[-2].ttype, yyvsp[0].ttype); ;}
    break;

  case 283:
#line 1494 "c-parse.y"
    { yyval.ttype = build_tree_list (yyvsp[-1].ttype, yyvsp[0].ttype); ;}
    break;

  case 284:
#line 1496 "c-parse.y"
    { yyval.ttype = build_tree_list (yyvsp[-1].ttype, yyvsp[0].ttype); ;}
    break;

  case 285:
#line 1501 "c-parse.y"
    { yyval.ttype = NULL_TREE; ;}
    break;

  case 287:
#line 1507 "c-parse.y"
    { yyval.ttype = tree_cons (NULL_TREE, yyvsp[0].ttype, NULL_TREE); ;}
    break;

  case 288:
#line 1509 "c-parse.y"
    { yyval.ttype = tree_cons (NULL_TREE, yyvsp[0].ttype, yyvsp[-1].ttype); ;}
    break;

  case 289:
#line 1514 "c-parse.y"
    { yyval.ttype = NULL_TREE; ;}
    break;

  case 290:
#line 1516 "c-parse.y"
    { yyval.ttype = tree_cons (NULL_TREE, yyvsp[0].ttype, yyvsp[-1].ttype); ;}
    break;

  case 291:
#line 1521 "c-parse.y"
    { yyval.ttype = yyvsp[-1].ttype; ;}
    break;

  case 292:
#line 1524 "c-parse.y"
    { yyval.ttype = make_pointer_declarator (yyvsp[-1].ttype, yyvsp[0].ttype); ;}
    break;

  case 293:
#line 1526 "c-parse.y"
    { yyval.ttype = make_pointer_declarator (yyvsp[0].ttype, NULL_TREE); ;}
    break;

  case 294:
#line 1528 "c-parse.y"
    { yyval.ttype = build_nt (CALL_EXPR, yyvsp[-2].ttype, yyvsp[0].ttype, NULL_TREE); ;}
    break;

  case 295:
#line 1530 "c-parse.y"
    { yyval.ttype = build_nt (ARRAY_REF, yyvsp[-3].ttype, yyvsp[-1].ttype); ;}
    break;

  case 296:
#line 1532 "c-parse.y"
    { yyval.ttype = build_nt (ARRAY_REF, yyvsp[-2].ttype, NULL_TREE); ;}
    break;

  case 297:
#line 1534 "c-parse.y"
    { yyval.ttype = build_nt (CALL_EXPR, NULL_TREE, yyvsp[0].ttype, NULL_TREE); ;}
    break;

  case 298:
#line 1536 "c-parse.y"
    { yyval.ttype = build_nt (ARRAY_REF, NULL_TREE, yyvsp[-1].ttype); ;}
    break;

  case 299:
#line 1538 "c-parse.y"
    { yyval.ttype = build_nt (ARRAY_REF, NULL_TREE, NULL_TREE); ;}
    break;

  case 300:
#line 1542 "c-parse.y"
    { yyval.ttype = yyvsp[0].ttype; ;}
    break;

  case 301:
#line 1551 "c-parse.y"
    {
		  if (pedantic && yyvsp[0].ends_in_label)
		    pedwarn ("ANSI C forbids label at end of compound statement");
		;}
    break;

  case 303:
#line 1560 "c-parse.y"
    { yyval.ends_in_label = yyvsp[0].ends_in_label; ;}
    break;

  case 304:
#line 1562 "c-parse.y"
    { yyval.ends_in_label = 0; ;}
    break;

  case 305:
#line 1566 "c-parse.y"
    { if (pedantic)
		    pedwarn ("ANSI C forbids mixed declarations and code");
		  yyval.ends_in_label = 0; ;}
    break;

  case 309:
#line 1580 "c-parse.y"
    { emit_line_note (input_filename, lineno);
		  pushlevel (0);
		  clear_last_expr ();
		  push_momentary ();
		  expand_start_bindings (0);
		;}
    break;

  case 311:
#line 1593 "c-parse.y"
    { if (pedantic)
		    pedwarn ("ANSI C forbids label declarations"); ;}
    break;

  case 314:
#line 1604 "c-parse.y"
    { tree link;
		  for (link = yyvsp[-1].ttype; link; link = TREE_CHAIN (link))
		    {
		      tree label = shadow_label (TREE_VALUE (link));
		      C_DECLARED_LABEL_FLAG (label) = 1;
		      declare_nonlocal_label (label);
		    }
		;}
    break;

  case 315:
#line 1618 "c-parse.y"
    {;}
    break;

  case 317:
#line 1622 "c-parse.y"
    { compstmt_count++; ;}
    break;

  case 318:
#line 1625 "c-parse.y"
    { yyval.ttype = convert (void_type_node, integer_zero_node); ;}
    break;

  case 319:
#line 1627 "c-parse.y"
    { emit_line_note (input_filename, lineno);
		  expand_end_bindings (getdecls (), 1, 0);
		  yyval.ttype = poplevel (1, 1, 0);
		  if (yychar == CONSTANT || yychar == STRING)
		    pop_momentary_nofree ();
		  else
		    pop_momentary (); ;}
    break;

  case 320:
#line 1635 "c-parse.y"
    { emit_line_note (input_filename, lineno);
		  expand_end_bindings (getdecls (), kept_level_p (), 0);
		  yyval.ttype = poplevel (kept_level_p (), 0, 0);
		  if (yychar == CONSTANT || yychar == STRING)
		    pop_momentary_nofree ();
		  else
		    pop_momentary (); ;}
    break;

  case 321:
#line 1643 "c-parse.y"
    { emit_line_note (input_filename, lineno);
		  expand_end_bindings (getdecls (), kept_level_p (), 0);
		  yyval.ttype = poplevel (kept_level_p (), 0, 0);
		  if (yychar == CONSTANT || yychar == STRING)
		    pop_momentary_nofree ();
		  else
		    pop_momentary (); ;}
    break;

  case 324:
#line 1663 "c-parse.y"
    { emit_line_note (yyvsp[-5].filename, yyvsp[-4].lineno);
		  c_expand_start_cond (truthvalue_conversion (yyvsp[-1].ttype), 0, 
				       compstmt_count);
		  yyval.itype = stmt_count;
		  if_stmt_file = yyvsp[-5].filename;
		  if_stmt_line = yyvsp[-4].lineno;
		  position_after_white_space (); ;}
    break;

  case 325:
#line 1677 "c-parse.y"
    { stmt_count++;
		  compstmt_count++;
		  emit_line_note (yyvsp[-2].filename, yyvsp[-1].lineno);
		  /* See comment in `while' alternative, above.  */
		  emit_nop ();
		  expand_start_loop_continue_elsewhere (1);
		  position_after_white_space (); ;}
    break;

  case 326:
#line 1685 "c-parse.y"
    { expand_loop_continue_here (); ;}
    break;

  case 327:
#line 1689 "c-parse.y"
    { yyval.filename = input_filename; ;}
    break;

  case 328:
#line 1693 "c-parse.y"
    { yyval.lineno = lineno; ;}
    break;

  case 329:
#line 1698 "c-parse.y"
    { ;}
    break;

  case 330:
#line 1703 "c-parse.y"
    { ;}
    break;

  case 331:
#line 1708 "c-parse.y"
    { yyval.ends_in_label = yyvsp[0].ends_in_label; ;}
    break;

  case 332:
#line 1713 "c-parse.y"
    { yyval.ends_in_label = 0; ;}
    break;

  case 333:
#line 1715 "c-parse.y"
    { yyval.ends_in_label = 1; ;}
    break;

  case 334:
#line 1721 "c-parse.y"
    { stmt_count++; ;}
    break;

  case 336:
#line 1724 "c-parse.y"
    { stmt_count++;
		  emit_line_note (yyvsp[-3].filename, yyvsp[-2].lineno);
/* It appears that this should not be done--that a non-lvalue array
   shouldn't get an error if the value isn't used.
   Section 3.2.2.1 says that an array lvalue gets converted to a pointer
   if it appears as a top-level expression,
   but says nothing about non-lvalue arrays.  */
#if 0
		  /* Call default_conversion to get an error
		     on referring to a register array if pedantic.  */
		  if (TREE_CODE (TREE_TYPE (yyvsp[-1].ttype)) == ARRAY_TYPE
		      || TREE_CODE (TREE_TYPE (yyvsp[-1].ttype)) == FUNCTION_TYPE)
		    yyvsp[-1].ttype = default_conversion (yyvsp[-1].ttype);
#endif
		  iterator_expand (yyvsp[-1].ttype);
		  clear_momentary (); ;}
    break;

  case 337:
#line 1741 "c-parse.y"
    { c_expand_start_else ();
		  yyvsp[-1].itype = stmt_count;
		  position_after_white_space (); ;}
    break;

  case 338:
#line 1745 "c-parse.y"
    { c_expand_end_cond ();
		  if (extra_warnings && stmt_count == yyvsp[-3].itype)
		    warning ("empty body in an else-statement"); ;}
    break;

  case 339:
#line 1749 "c-parse.y"
    { c_expand_end_cond ();
		  /* This warning is here instead of in simple_if, because we
		     do not want a warning if an empty if is followed by an
		     else statement.  Increment stmt_count so we don't
		     give a second error if this is a nested `if'.  */
		  if (extra_warnings && stmt_count++ == yyvsp[0].itype)
		    warning_with_file_and_line (if_stmt_file, if_stmt_line,
						"empty body in an if-statement"); ;}
    break;

  case 340:
#line 1761 "c-parse.y"
    { c_expand_end_cond (); ;}
    break;

  case 341:
#line 1763 "c-parse.y"
    { stmt_count++;
		  emit_line_note (yyvsp[-2].filename, yyvsp[-1].lineno);
		  /* The emit_nop used to come before emit_line_note,
		     but that made the nop seem like part of the preceding line.
		     And that was confusing when the preceding line was
		     inside of an if statement and was not really executed.
		     I think it ought to work to put the nop after the line number.
		     We will see.  --rms, July 15, 1991.  */
		  emit_nop (); ;}
    break;

  case 342:
#line 1773 "c-parse.y"
    { /* Don't start the loop till we have succeeded
		     in parsing the end test.  This is to make sure
		     that we end every loop we start.  */
		  expand_start_loop (1);
		  emit_line_note (input_filename, lineno);
		  expand_exit_loop_if_false (NULL_PTR,
					     truthvalue_conversion (yyvsp[-1].ttype));
		  position_after_white_space (); ;}
    break;

  case 343:
#line 1782 "c-parse.y"
    { expand_end_loop (); ;}
    break;

  case 344:
#line 1785 "c-parse.y"
    { emit_line_note (input_filename, lineno);
		  expand_exit_loop_if_false (NULL_PTR,
					     truthvalue_conversion (yyvsp[-2].ttype));
		  expand_end_loop ();
		  clear_momentary (); ;}
    break;

  case 345:
#line 1792 "c-parse.y"
    { expand_end_loop ();
		  clear_momentary (); ;}
    break;

  case 346:
#line 1796 "c-parse.y"
    { stmt_count++;
		  emit_line_note (yyvsp[-5].filename, yyvsp[-4].lineno);
		  /* See comment in `while' alternative, above.  */
		  emit_nop ();
		  if (yyvsp[-1].ttype) c_expand_expr_stmt (yyvsp[-1].ttype);
		  /* Next step is to call expand_start_loop_continue_elsewhere,
		     but wait till after we parse the entire for (...).
		     Otherwise, invalid input might cause us to call that
		     fn without calling expand_end_loop.  */
		;}
    break;

  case 347:
#line 1808 "c-parse.y"
    { yyvsp[0].lineno = lineno;
		  yyval.filename = input_filename; ;}
    break;

  case 348:
#line 1811 "c-parse.y"
    { 
		  /* Start the loop.  Doing this after parsing
		     all the expressions ensures we will end the loop.  */
		  expand_start_loop_continue_elsewhere (1);
		  /* Emit the end-test, with a line number.  */
		  emit_line_note (yyvsp[-2].filename, yyvsp[-3].lineno);
		  if (yyvsp[-4].ttype)
		    expand_exit_loop_if_false (NULL_PTR,
					       truthvalue_conversion (yyvsp[-4].ttype));
		  /* Don't let the tree nodes for $9 be discarded by
		     clear_momentary during the parsing of the next stmt.  */
		  push_momentary ();
		  yyvsp[-3].lineno = lineno;
		  yyvsp[-2].filename = input_filename;
		  position_after_white_space (); ;}
    break;

  case 349:
#line 1827 "c-parse.y"
    { /* Emit the increment expression, with a line number.  */
		  emit_line_note (yyvsp[-4].filename, yyvsp[-5].lineno);
		  expand_loop_continue_here ();
		  if (yyvsp[-3].ttype)
		    c_expand_expr_stmt (yyvsp[-3].ttype);
		  if (yychar == CONSTANT || yychar == STRING)
		    pop_momentary_nofree ();
		  else
		    pop_momentary ();
		  expand_end_loop (); ;}
    break;

  case 350:
#line 1842 "c-parse.y"
    { stmt_count++;
		  emit_line_note (yyvsp[-5].filename, yyvsp[-4].lineno);
		  emit_nop ();
		  if (pedantic)
		    pedwarn ("ANSI C forbids declarations in for");
		;}
    break;

  case 351:
#line 1849 "c-parse.y"
    { yyvsp[0].lineno = lineno;
		  yyval.filename = input_filename; ;}
    break;

  case 352:
#line 1852 "c-parse.y"
    { expand_start_loop_continue_elsewhere (1);
		  emit_line_note (yyvsp[-2].filename, yyvsp[-3].lineno);
		  if (yyvsp[-4].ttype)
		    expand_exit_loop_if_false (NULL_PTR,
					       truthvalue_conversion (yyvsp[-4].ttype));
		  push_momentary ();
		  yyvsp[-3].lineno = lineno;
		  yyvsp[-2].filename = input_filename;
		  position_after_white_space (); ;}
    break;

  case 353:
#line 1862 "c-parse.y"
    { emit_line_note (yyvsp[-4].filename, yyvsp[-5].lineno);
		  expand_loop_continue_here ();
		  if (yyvsp[-3].ttype)
		    c_expand_expr_stmt (yyvsp[-3].ttype);
		  if (yychar == CONSTANT || yychar == STRING)
		    pop_momentary_nofree ();
		  else
		    pop_momentary ();
		  expand_end_loop ();
		  /* and the declaration's binding level, as compstmt ends one */
		  emit_line_note (input_filename, lineno);
		  expand_end_bindings (getdecls (), kept_level_p (), 0);
		  poplevel (kept_level_p (), 0, 0);
		  if (yychar == CONSTANT || yychar == STRING)
		    pop_momentary_nofree ();
		  else
		    pop_momentary (); ;}
    break;

  case 354:
#line 1880 "c-parse.y"
    { stmt_count++;
		  emit_line_note (yyvsp[-5].filename, yyvsp[-4].lineno);
		  c_expand_start_case (yyvsp[-1].ttype);
		  /* Don't let the tree nodes for $3 be discarded by
		     clear_momentary during the parsing of the next stmt.  */
		  push_momentary ();
		  position_after_white_space (); ;}
    break;

  case 355:
#line 1888 "c-parse.y"
    { expand_end_case (yyvsp[-3].ttype);
		  if (yychar == CONSTANT || yychar == STRING)
		    pop_momentary_nofree ();
		  else
		    pop_momentary (); ;}
    break;

  case 356:
#line 1894 "c-parse.y"
    { stmt_count++;
		  emit_line_note (yyvsp[-3].filename, yyvsp[-2].lineno);
		  if ( ! expand_exit_something ())
		    error ("break statement not within loop or switch"); ;}
    break;

  case 357:
#line 1899 "c-parse.y"
    { stmt_count++;
		  emit_line_note (yyvsp[-3].filename, yyvsp[-2].lineno);
		  if (! expand_continue_loop (NULL_PTR))
		    error ("continue statement not within a loop"); ;}
    break;

  case 358:
#line 1904 "c-parse.y"
    { stmt_count++;
		  emit_line_note (yyvsp[-3].filename, yyvsp[-2].lineno);
		  c_expand_return (NULL_TREE); ;}
    break;

  case 359:
#line 1908 "c-parse.y"
    { stmt_count++;
		  emit_line_note (yyvsp[-4].filename, yyvsp[-3].lineno);
		  c_expand_return (yyvsp[-1].ttype); ;}
    break;

  case 360:
#line 1912 "c-parse.y"
    { stmt_count++;
		  emit_line_note (yyvsp[-7].filename, yyvsp[-6].lineno);
		  STRIP_NOPS (yyvsp[-2].ttype);
		  if ((TREE_CODE (yyvsp[-2].ttype) == ADDR_EXPR
		       && TREE_CODE (TREE_OPERAND (yyvsp[-2].ttype, 0)) == STRING_CST)
		      || TREE_CODE (yyvsp[-2].ttype) == STRING_CST)
		    expand_asm (yyvsp[-2].ttype);
		  else
		    error ("argument of `asm' is not a constant string"); ;}
    break;

  case 361:
#line 1923 "c-parse.y"
    { stmt_count++;
		  emit_line_note (yyvsp[-9].filename, yyvsp[-8].lineno);
		  c_expand_asm_operands (yyvsp[-4].ttype, yyvsp[-2].ttype, NULL_TREE, NULL_TREE,
					 yyvsp[-6].ttype == ridpointers[(int)RID_VOLATILE],
					 input_filename, lineno); ;}
    break;

  case 362:
#line 1930 "c-parse.y"
    { stmt_count++;
		  emit_line_note (yyvsp[-11].filename, yyvsp[-10].lineno);
		  c_expand_asm_operands (yyvsp[-6].ttype, yyvsp[-4].ttype, yyvsp[-2].ttype, NULL_TREE,
					 yyvsp[-8].ttype == ridpointers[(int)RID_VOLATILE],
					 input_filename, lineno); ;}
    break;

  case 363:
#line 1938 "c-parse.y"
    { stmt_count++;
		  emit_line_note (yyvsp[-13].filename, yyvsp[-12].lineno);
		  c_expand_asm_operands (yyvsp[-8].ttype, yyvsp[-6].ttype, yyvsp[-4].ttype, yyvsp[-2].ttype,
					 yyvsp[-10].ttype == ridpointers[(int)RID_VOLATILE],
					 input_filename, lineno); ;}
    break;

  case 364:
#line 1944 "c-parse.y"
    { tree decl;
		  stmt_count++;
		  emit_line_note (yyvsp[-4].filename, yyvsp[-3].lineno);
		  decl = lookup_label (yyvsp[-1].ttype);
		  if (decl != 0)
		    {
		      TREE_USED (decl) = 1;
		      expand_goto (decl);
		    }
		;}
    break;

  case 365:
#line 1955 "c-parse.y"
    { if (pedantic)
		    pedwarn ("ANSI C forbids `goto *expr;'");
		  stmt_count++;
		  emit_line_note (yyvsp[-5].filename, yyvsp[-4].lineno);
		  expand_computed_goto (convert (ptr_type_node, yyvsp[-1].ttype)); ;}
    break;

  case 368:
#line 1970 "c-parse.y"
    {
	    /* The value returned by this action is  */
	    /*      1 if everything is OK */ 
	    /*      0 in case of error or already bound iterator */

	    yyval.itype = 0;
	    if (TREE_CODE (yyvsp[-1].ttype) != VAR_DECL)
	      error ("invalid `for (ITERATOR)' syntax");
	    else if (! ITERATOR_P (yyvsp[-1].ttype))
	      error ("`%s' is not an iterator",
		     IDENTIFIER_POINTER (DECL_NAME (yyvsp[-1].ttype)));
	    else if (ITERATOR_BOUND_P (yyvsp[-1].ttype))
	      error ("`for (%s)' inside expansion of same iterator",
		     IDENTIFIER_POINTER (DECL_NAME (yyvsp[-1].ttype)));
	    else
	      {
		yyval.itype = 1;
		iterator_for_loop_start (yyvsp[-1].ttype);
	      }
	  ;}
    break;

  case 369:
#line 1991 "c-parse.y"
    {
	    if (yyvsp[-1].itype)
	      iterator_for_loop_end (yyvsp[-3].ttype);
	  ;}
    break;

  case 370:
#line 2026 "c-parse.y"
    { register tree value = check_case_value (yyvsp[-1].ttype);
		  register tree label
		    = build_decl (LABEL_DECL, NULL_TREE, NULL_TREE);

		  stmt_count++;

		  if (value != error_mark_node)
		    {
		      tree duplicate;
		      int success;

		      if (pedantic && ! INTEGRAL_TYPE_P (TREE_TYPE (value)))
			pedwarn ("label must have integral type in ANSI C");

		      success = pushcase (value, convert_and_check,
					  label, &duplicate);

		      if (success == 1)
			error ("case label not within a switch statement");
		      else if (success == 2)
			{
			  error ("duplicate case value");
			  error_with_decl (duplicate, "this is the first entry for that value");
			}
		      else if (success == 3)
			warning ("case value out of range");
		      else if (success == 5)
			error ("case label within scope of cleanup or variable array");
		    }
		  position_after_white_space (); ;}
    break;

  case 371:
#line 2057 "c-parse.y"
    { register tree value1 = check_case_value (yyvsp[-3].ttype);
		  register tree value2 = check_case_value (yyvsp[-1].ttype);
		  register tree label
		    = build_decl (LABEL_DECL, NULL_TREE, NULL_TREE);

		  if (pedantic)
		    pedwarn ("ANSI C forbids case ranges");
		  stmt_count++;

		  if (value1 != error_mark_node && value2 != error_mark_node)
		    {
		      tree duplicate;
		      int success = pushcase_range (value1, value2,
						    convert_and_check, label,
						    &duplicate);
		      if (success == 1)
			error ("case label not within a switch statement");
		      else if (success == 2)
			{
			  error ("duplicate case value");
			  error_with_decl (duplicate, "this is the first entry for that value");
			}
		      else if (success == 3)
			warning ("case value out of range");
		      else if (success == 4)
			warning ("empty case range");
		      else if (success == 5)
			error ("case label within scope of cleanup or variable array");
		    }
		  position_after_white_space (); ;}
    break;

  case 372:
#line 2088 "c-parse.y"
    {
		  tree duplicate;
		  register tree label
		    = build_decl (LABEL_DECL, NULL_TREE, NULL_TREE);
		  int success = pushcase (NULL_TREE, 0, label, &duplicate);
		  stmt_count++;
		  if (success == 1)
		    error ("default label not within a switch statement");
		  else if (success == 2)
		    {
		      error ("multiple default labels in one switch");
		      error_with_decl (duplicate, "this is the first default label");
		    }
		  position_after_white_space (); ;}
    break;

  case 373:
#line 2103 "c-parse.y"
    { tree label = define_label (input_filename, lineno, yyvsp[-2].ttype);
		  stmt_count++;
		  emit_nop ();
		  if (label)
		    {
		      expand_label (label);
		      decl_attributes (label, yyvsp[0].ttype, NULL_TREE);
		    }
		  position_after_white_space (); ;}
    break;

  case 374:
#line 2118 "c-parse.y"
    { emit_line_note (input_filename, lineno);
		  yyval.ttype = NULL_TREE; ;}
    break;

  case 375:
#line 2121 "c-parse.y"
    { emit_line_note (input_filename, lineno); ;}
    break;

  case 376:
#line 2126 "c-parse.y"
    { yyval.ttype = NULL_TREE; ;}
    break;

  case 378:
#line 2133 "c-parse.y"
    { yyval.ttype = NULL_TREE; ;}
    break;

  case 381:
#line 2140 "c-parse.y"
    { yyval.ttype = chainon (yyvsp[-2].ttype, yyvsp[0].ttype); ;}
    break;

  case 382:
#line 2145 "c-parse.y"
    { yyval.ttype = build_tree_list (yyvsp[-3].ttype, yyvsp[-1].ttype); ;}
    break;

  case 383:
#line 2150 "c-parse.y"
    { yyval.ttype = tree_cons (NULL_TREE, combine_strings (yyvsp[0].ttype), NULL_TREE); ;}
    break;

  case 384:
#line 2152 "c-parse.y"
    { yyval.ttype = tree_cons (NULL_TREE, combine_strings (yyvsp[0].ttype), yyvsp[-2].ttype); ;}
    break;

  case 385:
#line 2158 "c-parse.y"
    { pushlevel (0);
		  clear_parm_order ();
		  declare_parm_level (0); ;}
    break;

  case 386:
#line 2162 "c-parse.y"
    { yyval.ttype = yyvsp[0].ttype;
		  parmlist_tags_warning ();
		  poplevel (0, 0, 0); ;}
    break;

  case 388:
#line 2170 "c-parse.y"
    { tree parm;
		  if (pedantic)
		    pedwarn ("ANSI C forbids forward parameter declarations");
		  /* Mark the forward decls as such.  */
		  for (parm = getdecls (); parm; parm = TREE_CHAIN (parm))
		    TREE_ASM_WRITTEN (parm) = 1;
		  clear_parm_order (); ;}
    break;

  case 389:
#line 2178 "c-parse.y"
    { yyval.ttype = yyvsp[0].ttype; ;}
    break;

  case 390:
#line 2180 "c-parse.y"
    { yyval.ttype = tree_cons (NULL_TREE, NULL_TREE, NULL_TREE); ;}
    break;

  case 391:
#line 2186 "c-parse.y"
    { yyval.ttype = get_parm_info (0); ;}
    break;

  case 392:
#line 2188 "c-parse.y"
    { yyval.ttype = get_parm_info (0);
		  /* Gcc used to allow this as an extension.  However, it does
		     not work for all targets, and thus has been disabled.
		     Also, since func (...) and func () are indistinguishable,
		     it caused problems with the code in expand_builtin which
		     tries to verify that BUILT_IN_NEXT_ARG is being used
		     correctly.  */
		  error ("ANSI C requires a named argument before `...'");
		;}
    break;

  case 393:
#line 2198 "c-parse.y"
    { yyval.ttype = get_parm_info (1); ;}
    break;

  case 394:
#line 2200 "c-parse.y"
    { yyval.ttype = get_parm_info (0); ;}
    break;

  case 395:
#line 2205 "c-parse.y"
    { push_parm_decl (yyvsp[0].ttype); ;}
    break;

  case 396:
#line 2207 "c-parse.y"
    { push_parm_decl (yyvsp[0].ttype); ;}
    break;

  case 397:
#line 2214 "c-parse.y"
    { yyval.ttype = build_tree_list (build_tree_list (current_declspecs,
							 yyvsp[-1].ttype),
					build_tree_list (prefix_attributes,
							 yyvsp[0].ttype));
		  current_declspecs = TREE_VALUE (declspec_stack);
		  prefix_attributes = TREE_PURPOSE (declspec_stack);
		  declspec_stack = TREE_CHAIN (declspec_stack);
		  resume_momentary (yyvsp[-2].itype); ;}
    break;

  case 398:
#line 2223 "c-parse.y"
    { yyval.ttype = build_tree_list (build_tree_list (current_declspecs,
							 yyvsp[-1].ttype),
					build_tree_list (prefix_attributes,
							 yyvsp[0].ttype)); 
		  current_declspecs = TREE_VALUE (declspec_stack);
		  prefix_attributes = TREE_PURPOSE (declspec_stack);
		  declspec_stack = TREE_CHAIN (declspec_stack);
		  resume_momentary (yyvsp[-2].itype); ;}
    break;

  case 399:
#line 2232 "c-parse.y"
    { yyval.ttype = build_tree_list (build_tree_list (current_declspecs,
							 yyvsp[-1].ttype),
					build_tree_list (prefix_attributes,
							 yyvsp[0].ttype));
		  current_declspecs = TREE_VALUE (declspec_stack);
		  prefix_attributes = TREE_PURPOSE (declspec_stack);
		  declspec_stack = TREE_CHAIN (declspec_stack);
		  resume_momentary (yyvsp[-2].itype); ;}
    break;

  case 400:
#line 2241 "c-parse.y"
    { yyval.ttype = build_tree_list (build_tree_list (current_declspecs,
							 yyvsp[-1].ttype),
					build_tree_list (prefix_attributes,
							 yyvsp[0].ttype));
		  current_declspecs = TREE_VALUE (declspec_stack);
		  prefix_attributes = TREE_PURPOSE (declspec_stack);
		  declspec_stack = TREE_CHAIN (declspec_stack);
		  resume_momentary (yyvsp[-2].itype);  ;}
    break;

  case 401:
#line 2251 "c-parse.y"
    { yyval.ttype = build_tree_list (build_tree_list (current_declspecs,
							 yyvsp[-1].ttype),
					build_tree_list (prefix_attributes,
							 yyvsp[0].ttype));
		  current_declspecs = TREE_VALUE (declspec_stack);
		  prefix_attributes = TREE_PURPOSE (declspec_stack);
		  declspec_stack = TREE_CHAIN (declspec_stack);
		  resume_momentary (yyvsp[-2].itype);  ;}
    break;

  case 402:
#line 2265 "c-parse.y"
    { pushlevel (0);
		  clear_parm_order ();
		  declare_parm_level (1); ;}
    break;

  case 403:
#line 2269 "c-parse.y"
    { yyval.ttype = yyvsp[0].ttype;
		  parmlist_tags_warning ();
		  poplevel (0, 0, 0); ;}
    break;

  case 405:
#line 2277 "c-parse.y"
    { tree t;
		  for (t = yyvsp[-1].ttype; t; t = TREE_CHAIN (t))
		    if (TREE_VALUE (t) == NULL_TREE)
		      error ("`...' in old-style identifier list");
		  yyval.ttype = tree_cons (NULL_TREE, NULL_TREE, yyvsp[-1].ttype); ;}
    break;

  case 406:
#line 2287 "c-parse.y"
    { yyval.ttype = build_tree_list (NULL_TREE, yyvsp[0].ttype); ;}
    break;

  case 407:
#line 2289 "c-parse.y"
    { yyval.ttype = chainon (yyvsp[-2].ttype, build_tree_list (NULL_TREE, yyvsp[0].ttype)); ;}
    break;

  case 408:
#line 2295 "c-parse.y"
    { yyval.ttype = build_tree_list (NULL_TREE, yyvsp[0].ttype); ;}
    break;

  case 409:
#line 2297 "c-parse.y"
    { yyval.ttype = chainon (yyvsp[-2].ttype, build_tree_list (NULL_TREE, yyvsp[0].ttype)); ;}
    break;

  case 410:
#line 2302 "c-parse.y"
    { yyval.itype = pedantic;
		  pedantic = 0; ;}
    break;


    }

/* Line 1010 of yacc.c.  */
#line 4683 "c-parse.c"

  yyvsp -= yylen;
  yyssp -= yylen;


  YY_STACK_PRINT (yyss, yyssp);

  *++yyvsp = yyval;


  /* Now `shift' the result of the reduction.  Determine what state
     that goes to, based on the state we popped back to and the rule
     number reduced by.  */

  yyn = yyr1[yyn];

  yystate = yypgoto[yyn - YYNTOKENS] + *yyssp;
  if (0 <= yystate && yystate <= YYLAST && yycheck[yystate] == *yyssp)
    yystate = yytable[yystate];
  else
    yystate = yydefgoto[yyn - YYNTOKENS];

  goto yynewstate;


/*------------------------------------.
| yyerrlab -- here on detecting error |
`------------------------------------*/
yyerrlab:
  /* If not already recovering from an error, report this error.  */
  if (!yyerrstatus)
    {
      ++yynerrs;
#if YYERROR_VERBOSE
      yyn = yypact[yystate];

      if (YYPACT_NINF < yyn && yyn < YYLAST)
	{
	  YYSIZE_T yysize = 0;
	  int yytype = YYTRANSLATE (yychar);
	  const char* yyprefix;
	  char *yymsg;
	  int yyx;

	  /* Start YYX at -YYN if negative to avoid negative indexes in
	     YYCHECK.  */
	  int yyxbegin = yyn < 0 ? -yyn : 0;

	  /* Stay within bounds of both yycheck and yytname.  */
	  int yychecklim = YYLAST - yyn;
	  int yyxend = yychecklim < YYNTOKENS ? yychecklim : YYNTOKENS;
	  int yycount = 0;

	  yyprefix = ", expecting ";
	  for (yyx = yyxbegin; yyx < yyxend; ++yyx)
	    if (yycheck[yyx + yyn] == yyx && yyx != YYTERROR)
	      {
		yysize += yystrlen (yyprefix) + yystrlen (yytname [yyx]);
		yycount += 1;
		if (yycount == 5)
		  {
		    yysize = 0;
		    break;
		  }
	      }
	  yysize += (sizeof ("syntax error, unexpected ")
		     + yystrlen (yytname[yytype]));
	  yymsg = (char *) YYSTACK_ALLOC (yysize);
	  if (yymsg != 0)
	    {
	      char *yyp = yystpcpy (yymsg, "syntax error, unexpected ");
	      yyp = yystpcpy (yyp, yytname[yytype]);

	      if (yycount < 5)
		{
		  yyprefix = ", expecting ";
		  for (yyx = yyxbegin; yyx < yyxend; ++yyx)
		    if (yycheck[yyx + yyn] == yyx && yyx != YYTERROR)
		      {
			yyp = yystpcpy (yyp, yyprefix);
			yyp = yystpcpy (yyp, yytname[yyx]);
			yyprefix = " or ";
		      }
		}
	      yyerror (yymsg);
	      YYSTACK_FREE (yymsg);
	    }
	  else
	    yyerror ("syntax error; also virtual memory exhausted");
	}
      else
#endif /* YYERROR_VERBOSE */
	yyerror ("syntax error");
    }



  if (yyerrstatus == 3)
    {
      /* If just tried and failed to reuse lookahead token after an
	 error, discard it.  */

      if (yychar <= YYEOF)
        {
          /* If at end of input, pop the error token,
	     then the rest of the stack, then return failure.  */
	  if (yychar == YYEOF)
	     for (;;)
	       {
		 YYPOPSTACK;
		 if (yyssp == yyss)
		   YYABORT;
		 YYDSYMPRINTF ("Error: popping", yystos[*yyssp], yyvsp, yylsp);
		 yydestruct (yystos[*yyssp], yyvsp);
	       }
        }
      else
	{
	  YYDSYMPRINTF ("Error: discarding", yytoken, &yylval, &yylloc);
	  yydestruct (yytoken, &yylval);
	  yychar = YYEMPTY;

	}
    }

  /* Else will try to reuse lookahead token after shifting the error
     token.  */
  goto yyerrlab1;


/*---------------------------------------------------.
| yyerrorlab -- error raised explicitly by YYERROR.  |
`---------------------------------------------------*/
yyerrorlab:

#ifdef __GNUC__
  /* Pacify GCC when the user code never invokes YYERROR and the label
     yyerrorlab therefore never appears in user code.  */
  if (0)
     goto yyerrorlab;
#endif

  yyvsp -= yylen;
  yyssp -= yylen;
  yystate = *yyssp;
  goto yyerrlab1;


/*-------------------------------------------------------------.
| yyerrlab1 -- common code for both syntax error and YYERROR.  |
`-------------------------------------------------------------*/
yyerrlab1:
  yyerrstatus = 3;	/* Each real token shifted decrements this.  */

  for (;;)
    {
      yyn = yypact[yystate];
      if (yyn != YYPACT_NINF)
	{
	  yyn += YYTERROR;
	  if (0 <= yyn && yyn <= YYLAST && yycheck[yyn] == YYTERROR)
	    {
	      yyn = yytable[yyn];
	      if (0 < yyn)
		break;
	    }
	}

      /* Pop the current state because it cannot handle the error token.  */
      if (yyssp == yyss)
	YYABORT;

      YYDSYMPRINTF ("Error: popping", yystos[*yyssp], yyvsp, yylsp);
      yydestruct (yystos[yystate], yyvsp);
      YYPOPSTACK;
      yystate = *yyssp;
      YY_STACK_PRINT (yyss, yyssp);
    }

  if (yyn == YYFINAL)
    YYACCEPT;

  YYDPRINTF ((stderr, "Shifting error token, "));

  *++yyvsp = yylval;


  yystate = yyn;
  goto yynewstate;


/*-------------------------------------.
| yyacceptlab -- YYACCEPT comes here.  |
`-------------------------------------*/
yyacceptlab:
  yyresult = 0;
  goto yyreturn;

/*-----------------------------------.
| yyabortlab -- YYABORT comes here.  |
`-----------------------------------*/
yyabortlab:
  yyresult = 1;
  goto yyreturn;

#ifndef yyoverflow
/*----------------------------------------------.
| yyoverflowlab -- parser overflow comes here.  |
`----------------------------------------------*/
yyoverflowlab:
  yyerror ("parser stack overflow");
  yyresult = 2;
  /* Fall through.  */
#endif

yyreturn:
#ifndef yyoverflow
  if (yyss != yyssa)
    YYSTACK_FREE (yyss);
#endif
  return yyresult;
}


#line 2306 "c-parse.y"


