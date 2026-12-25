/* O5Script inside another program: compiles a script to machine code in memory
 * and calls it. The library needs an x86-64 processor with Linux or Windows.
 *
 *     o5s_program *p = o5s_compile(text, strlen(text), "hud.o5s");
 *     int line, col;
 *     if (o5s_errors(p)) puts(o5s_note(p, 0, &line, &col, 0));
 *     o5s_input_values(p)[0].num = 180;
 *     o5s_value v;
 *     if (o5s_call(p, 1, 0, 0, &v) == O5S_OK) printf("%.*s\n", (int)v.len, v.str);
 *     o5s_free(p);
 *
 * Any thread may compile and call, but only one at a time may use the same
 * program. A call runs on the stack of its thread and fails before that is full.
 * Texts are UTF-8. A pointer that a function returns belongs to the program:
 * names and notes stay until o5s_free, the rest until the next call. Numbers of
 * notes, functions and so on that do not exist are fine; only o5s_free takes 0
 * for a program. The library installs no signal handlers.
 */
#ifndef O5SCRIPT_H
#define O5SCRIPT_H
#include <stdint.h>
#ifndef O5S_API
#ifdef _WIN32
#define O5S_API __declspec(dllimport)
#else
#define O5S_API
#endif
#endif
#ifdef __cplusplus
extern "C" {
#endif

/* Changes when a program built against this file would break. */
#define O5S_ABI 4
O5S_API uint32_t o5s_abi(void);

typedef struct o5s_program o5s_program;
typedef enum { O5S_NONE, O5S_INT, O5S_NUM, O5S_BOOL, O5S_STR } o5s_type;
/* The type is not part of it: a script says what it takes and gives. */
typedef struct {
    union {
        int64_t i; /* O5S_INT, and O5S_BOOL as 0 or 1 */
        double num;
        const char *str; /* `len` bytes */
    };
    int64_t len;
} o5s_value;

/* ---- Compiling ---- */

/* Returns 0 only without memory. A program with errors has no functions.
 * `name` is what the messages call the script; 0 is fine. */
O5S_API o5s_program *o5s_compile(const char *text, int64_t len, const char *name);
O5S_API void o5s_free(o5s_program *);
O5S_API int o5s_errors(const o5s_program *);
/* Errors and warnings, in the order of the script. */
O5S_API int o5s_notes(const o5s_program *);
O5S_API const char *o5s_note(const o5s_program *, int note, int *line, int *col, int *is_error);

/* ---- What a script has ---- */

/* Function 0 is the main program, without a name; the others are the
 * `pub fun`s with at most 32 parameters, all of them of the types above. `type`
 * gets the result's type and `params` their number. */
O5S_API int o5s_functions(const o5s_program *);
O5S_API const char *o5s_function(const o5s_program *, int fun, o5s_type *type, int *params);
O5S_API o5s_type o5s_param(const o5s_program *, int fun, int param);

/* `ext Name: num;` is an input. Set it through the array, one value for each,
 * whenever it changes; a text has to stay where it is until it is replaced. The
 * array stays until o5s_free, and is 0 for a program with errors. */
O5S_API int o5s_inputs(const o5s_program *);
O5S_API const char *o5s_input(const o5s_program *, int input, o5s_type *type);
O5S_API o5s_value *o5s_input_values(o5s_program *);
/* Whether calling `fun` may read the input: if not, there is no need to set it. */
O5S_API int o5s_uses(const o5s_program *, int fun, int input);

/* `ext fun beep(hz: num): bool;` is a function that the host provides. Calling
 * one that is not bound fails, and so does one that returns something other
 * than 0. It may use other programs, but not the one that calls it, and has to
 * return: no longjmp and no exception may pass through the script. */
typedef int (*o5s_host_fun)(void *user, const o5s_value *args, o5s_value *result);
O5S_API int o5s_hosts(const o5s_program *);
O5S_API const char *o5s_host(const o5s_program *, int host, o5s_type *type, int *params);
O5S_API o5s_type o5s_host_param(const o5s_program *, int host, int param);
O5S_API void o5s_bind(o5s_program *, int host, o5s_host_fun fun, void *user);

/* ---- Running ---- */

typedef enum {
    O5S_OK,
    O5S_FAILED,   /* o5s_failure says why */
    O5S_TOO_LONG, /* stopped at the limit */
    O5S_MISUSE    /* no such function, too few arguments, or already running */
} o5s_status;
/* `result` may be 0. The globals keep what a run did to them, also when it
 * failed half way. Only when memory ran out they may start over. */
O5S_API o5s_status o5s_call(o5s_program *, int fun, const o5s_value *args, int count, o5s_value *result);
/* Why the last call failed, and where in the script; line 0 when unknown. Empty
 * when it did not fail. */
O5S_API const char *o5s_failure(const o5s_program *, int *line, int *col);
/* What was printed since this was last asked, up to 64 KB. */
O5S_API const char *o5s_output(o5s_program *, int64_t *len);
/* How many loop rounds and calls one call may take: 100 million unless set, 0
 * for no limit. */
O5S_API void o5s_limit(o5s_program *, int64_t steps);
/* The globals start over with the next call. */
O5S_API void o5s_reset(o5s_program *);

#ifdef __cplusplus
}
#endif
#endif
