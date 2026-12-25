// Going on after a compile error: runs a function and gives fls when it failed.
static i64 o5_try(O5 *c, void *f, void *x, void *y, void *z) {
    jmp_buf here, *outer = c->trap;
    i64 ok = 0;
    c->trap = &here;
    if (!setjmp(here)) { ((void (*)(void *, void *, void *))f)(x, y, z); ok = 1; }
    c->trap = outer;
    return ok;
}
// One name per signature.
#define try_item o5_try
#define try_stmt o5_try
#define try_body o5_try
#define try_global o5_try
#define try_part o5_try
#define try_check o5_try
#define try_format o5_try
#define try_doc o5_try
#define try_scan o5_try
static void *o5_message(O5 *c) { return o5_str(c, c->msg ? c->msg : "", c->msg ? strlen(c->msg) : 0); }
