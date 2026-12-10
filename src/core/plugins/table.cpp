// SPDX-License-Identifier: MIT
// table.insert, table.remove, table.move, table.concat and table.sort for plugins: the code of
// ltablib.c from Lua 5.5.1, changed so that a long loop can be stopped. A plugin's time limit is
// checked by hooks, which run between Lua instructions and at calls that Lua code makes, never
// inside a C function. A plugin chooses how often these loops run: table.move takes the range as
// arguments, and a __len or __index metamethod can report any length without spending memory.
//
// Changes from Lua's code:
// - Each function counts its work in steps and calls a checkpoint function after every
//   kStepsPerCheckpoint of them. The checkpoint ends the call by raising an error. A step is one
//   element moved or read, or one comparison. Comparing two strings also counts their lengths,
//   because strcoll reads them up to their first difference.
// - A step that can call a function counts as kStepsPerCheckpoint steps, so the checkpoint runs
//   between two such calls: Lectern's call hook stops only calls that Lua code makes, and the
//   function may be a slow C function. Such steps are reads and writes of a table that has a
//   metatable, calls of a comparison function written in C, and comparisons without a function
//   of values that are not two numbers or two strings, which may call __lt.
// - sort without a function reads a table without metatable once before it starts. When the
//   values are all numbers or all strings, each comparison counts a fixed number of steps, set by
//   the longest string, and does not look at its two values: that saved 18% of the time.
// - The checkpoint is the first upvalue of each function. A Steps counter carries it, and sort
//   passes the counter down to auxsort, partition and sort_comp.
// - table.create, table.pack and table.unpack are not copied: memory and the stack bound their
//   work.
// - Lua's internal macros (l_castU2S, l_unlikely and the like) are written out as C++ casts, and
//   the macros aux_getn, geti and seti as functions.
//
// Lua errors longjmp over these frames, so no object in them may have a destructor.
//
// Copyright (C) 1994-2026 Lua.org, PUC-Rio.
//
// Permission is hereby granted, free of charge, to any person obtaining
// a copy of this software and associated documentation files (the
// "Software"), to deal in the Software without restriction, including
// without limitation the rights to use, copy, modify, merge, publish,
// distribute, sublicense, and/or sell copies of the Software, and to
// permit persons to whom the Software is furnished to do so, subject to
// the following conditions:
//
// The above copyright notice and this permission notice shall be
// included in all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
// EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
// MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
// IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
// CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
// TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
// SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

#include "plugins/guarded_p.h"

#include <climits>
#include <cstddef>

namespace lectern::plugins {
namespace {

using std::ptrdiff_t;

// A step costs 15 to 200 nanoseconds, so the checkpoint runs every 0.2 ms or sooner.
constexpr ptrdiff_t kStepsPerCheckpoint = 1 << 10;

struct Steps {
  lua_State *L;
  lua_CFunction checkpoint;  /* may raise an error to end the call */
  ptrdiff_t countdown;  /* steps left before the next checkpoint */
  ptrdiff_t access;  /* extra steps for each element read or written */
  ptrdiff_t comparison;  /* steps of each comparison in a sort; 0 to look at the values */
};


/* The checkpoint is the first upvalue of the running function. */
Steps start_steps (lua_State *L) {
  return {L, lua_tocfunction(L, lua_upvalueindex(1)), kStepsPerCheckpoint, 0, 0};
}


/*
** Reading or writing the value at 'arg' may call a metamethod, which may
** be a C function: then each access is checked on its own.
*/
void watch_access (Steps *steps, lua_State *L, int arg) {
  if (lua_getmetatable(L, arg)) {
    lua_pop(L, 1);
    steps->access = kStepsPerCheckpoint;
  }
}


/*
** Counts 'n' steps of work, and the element accesses that come with them;
** every kStepsPerCheckpoint steps, calls the checkpoint.
*/
void count (Steps *steps, ptrdiff_t n) {
  steps->countdown -= n + steps->access;
  if (steps->countdown <= 0) {
    steps->countdown = kStepsPerCheckpoint;
    steps->checkpoint(steps->L);
  }
}


/*
** Operations that an object must define to mimic a table
** (some functions only need some of them)
*/
constexpr int TAB_R = 1;  /* read */
constexpr int TAB_W = 2;  /* write */
constexpr int TAB_L = 4;  /* length */
constexpr int TAB_RW = (TAB_R | TAB_W);  /* read/write */


int checkfield (lua_State *L, const char *key, int n) {
  lua_pushstring(L, key);
  return (lua_rawget(L, -n) != LUA_TNIL);
}


/*
** Check that 'arg' either is a table or can behave like one (that is,
** has a metatable with the required metamethods).
*/
void checktab (lua_State *L, int arg, int what) {
  int tp = lua_type(L, arg);
  if (tp != LUA_TTABLE) {  /* is it not a table? */
    int n = 1;  /* number of elements to pop */
    if (lua_getmetatable(L, arg) &&  /* must have metatable */
        (!(what & TAB_R) || checkfield(L, "__index", ++n)) &&
        (!(what & TAB_W) || checkfield(L, "__newindex", ++n)) &&
        (!(what & TAB_L) ||  /* strings don't need '__len' to have a length */
             tp == LUA_TSTRING || checkfield(L, "__len", ++n))) {
      lua_pop(L, n);  /* pop metatable and tested metamethods */
    }
    else
      luaL_checktype(L, arg, LUA_TTABLE);  /* force an error */
  }
}


lua_Integer aux_getn (lua_State *L, int n, int w) {
  checktab(L, n, w | TAB_L);
  return luaL_len(L, n);
}


int tinsert (lua_State *L) {
  Steps steps = start_steps(L);
  lua_Integer pos;  /* where to insert new element */
  lua_Integer e = aux_getn(L, 1, TAB_RW);
  watch_access(&steps, L, 1);
  e = luaL_intop(+, e, 1);  /* first empty element */
  switch (lua_gettop(L)) {
    case 2: {  /* called with only 2 arguments */
      pos = e;  /* insert new element at the end */
      break;
    }
    case 3: {
      lua_Integer i;
      pos = luaL_checkinteger(L, 2);  /* 2nd argument is the position */
      /* check whether 'pos' is in [1, e] */
      luaL_argcheck(L, (lua_Unsigned)pos - 1u < (lua_Unsigned)e, 2,
                       "position out of bounds");
      for (i = e; i > pos; i--) {  /* move up elements */
        count(&steps, 1);
        lua_geti(L, 1, i - 1);
        lua_seti(L, 1, i);  /* t[i] = t[i - 1] */
      }
      break;
    }
    default: {
      return luaL_error(L, "wrong number of arguments to 'insert'");
    }
  }
  lua_seti(L, 1, pos);  /* t[pos] = v */
  return 0;
}


int tremove (lua_State *L) {
  Steps steps = start_steps(L);
  lua_Integer size = aux_getn(L, 1, TAB_RW);
  watch_access(&steps, L, 1);
  lua_Integer pos = luaL_optinteger(L, 2, size);
  if (pos != size)  /* validate 'pos' if given */
    /* check whether 'pos' is in [1, size + 1] */
    luaL_argcheck(L, (lua_Unsigned)pos - 1u <= (lua_Unsigned)size, 2,
                     "position out of bounds");
  lua_geti(L, 1, pos);  /* result = t[pos] */
  for ( ; pos < size; pos++) {
    count(&steps, 1);
    lua_geti(L, 1, pos + 1);
    lua_seti(L, 1, pos);  /* t[pos] = t[pos + 1] */
  }
  lua_pushnil(L);
  lua_seti(L, 1, pos);  /* remove entry t[pos] */
  return 1;
}


/*
** Copy elements (1[f], ..., 1[e]) into (tt[t], tt[t+1], ...). Whenever
** possible, copy in increasing order, which is better for rehashing.
** "possible" means destination after original range, or smaller
** than origin, or copying to another table.
*/
int tmove (lua_State *L) {
  Steps steps = start_steps(L);
  lua_Integer f = luaL_checkinteger(L, 2);
  lua_Integer e = luaL_checkinteger(L, 3);
  lua_Integer t = luaL_checkinteger(L, 4);
  int tt = !lua_isnoneornil(L, 5) ? 5 : 1;  /* destination table */
  checktab(L, 1, TAB_R);
  checktab(L, tt, TAB_W);
  watch_access(&steps, L, 1);
  watch_access(&steps, L, tt);
  if (e >= f) {  /* otherwise, nothing to move */
    lua_Integer n, i;
    luaL_argcheck(L, f > 0 || e < LUA_MAXINTEGER + f, 3,
                  "too many elements to move");
    n = e - f + 1;  /* number of elements to move */
    luaL_argcheck(L, t <= LUA_MAXINTEGER - n + 1, 4,
                  "destination wrap around");
    if (t > e || t <= f || (tt != 1 && !lua_compare(L, 1, tt, LUA_OPEQ))) {
      for (i = 0; i < n; i++) {
        count(&steps, 1);
        lua_geti(L, 1, f + i);
        lua_seti(L, tt, t + i);
      }
    }
    else {
      for (i = n - 1; i >= 0; i--) {
        count(&steps, 1);
        lua_geti(L, 1, f + i);
        lua_seti(L, tt, t + i);
      }
    }
  }
  lua_pushvalue(L, tt);  /* return destination table */
  return 1;
}


void addfield (lua_State *L, luaL_Buffer *b, lua_Integer i) {
  lua_geti(L, 1, i);
  if (!lua_isstring(L, -1)) [[unlikely]]
    luaL_error(L, "invalid value (%s) at index %I in table for 'concat'",
                  luaL_typename(L, -1), (LUAI_UACINT)i);
  luaL_addvalue(b);
}


int tconcat (lua_State *L) {
  Steps steps = start_steps(L);
  luaL_Buffer b;
  lua_Integer last = aux_getn(L, 1, TAB_R);
  size_t lsep;
  watch_access(&steps, L, 1);
  const char *sep = luaL_optlstring(L, 2, "", &lsep);
  lua_Integer i = luaL_optinteger(L, 3, 1);
  last = luaL_optinteger(L, 4, last);
  luaL_buffinit(L, &b);
  for (; i < last; i++) {
    count(&steps, 1);
    addfield(L, &b, i);
    luaL_addlstring(&b, sep, lsep);
  }
  if (i == last)  /* add last value (if interval was not empty) */
    addfield(L, &b, i);
  luaL_pushresult(&b);
  return 1;
}


/*
** {======================================================
** Quicksort
** (based on 'Algorithms in MODULA-3', Robert Sedgewick;
**  Addison-Wesley, 1993.)
** =======================================================
*/


/*
** Type for array indices. These indices are always limited by INT_MAX,
** so it is safe to cast them to lua_Integer even for Lua 32 bits.
*/
typedef unsigned int IdxT;


/* Versions of lua_seti/lua_geti specialized for IdxT */
void geti (lua_State *L, int idt, IdxT idx) {
  lua_geti(L, idt, (lua_Integer)idx);
}

void seti (lua_State *L, int idt, IdxT idx) {
  lua_seti(L, idt, (lua_Integer)idx);
}


/* arrays larger than 'RANLIMIT' may use randomized pivots */
constexpr IdxT RANLIMIT = 100u;


void set2 (lua_State *L, IdxT i, IdxT j) {
  seti(L, 1, i);
  seti(L, 1, j);
}


/*
** Steps of 'a < b' without a function: strcoll reads strings up to their
** first difference, and any other values but numbers may call __lt.
*/
ptrdiff_t comparison_steps (lua_State *L, int a, int b) {
  int ta = lua_type(L, a), tb = lua_type(L, b);
  if (ta == LUA_TNUMBER && tb == LUA_TNUMBER)
    return 1;
  if (ta == LUA_TSTRING && tb == LUA_TSTRING)
    return 1 + (ptrdiff_t)(lua_rawlen(L, a) + lua_rawlen(L, b));
  return kStepsPerCheckpoint;
}


/*
** Return true iff value at stack index 'a' is less than the value at
** index 'b' (according to the order of the sort).
*/
int sort_comp (Steps *steps, lua_State *L, int a, int b) {
  count(steps, steps->comparison ? steps->comparison : comparison_steps(L, a, b));
  if (lua_isnil(L, 2)) {  /* no function? */
    return lua_compare(L, a, b, LUA_OPLT);  /* a < b */
  }
  else {  /* function */
    int res;
    lua_pushvalue(L, 2);    /* push function */
    lua_pushvalue(L, a-1);  /* -1 to compensate function */
    lua_pushvalue(L, b-2);  /* -2 to compensate function and 'a' */
    lua_call(L, 2, 1);      /* call function */
    res = lua_toboolean(L, -1);  /* get result */
    lua_pop(L, 1);          /* pop result */
    return res;
  }
}


/*
** Steps of each comparison without a function when the n values of the
** table are all numbers, or all strings; 0 when they are not. Nothing but
** the sort changes a table without metatable while it sorts such values,
** so each comparison need not look at its two values again.
*/
ptrdiff_t uniform_comparison (Steps *steps, lua_State *L, IdxT n) {
  int type = LUA_TNONE;
  size_t longest = 0;
  for (IdxT i = 1; i <= n; i++) {
    int t = lua_rawgeti(L, 1, (lua_Integer)i);
    if (t == LUA_TSTRING && lua_rawlen(L, -1) > longest)
      longest = lua_rawlen(L, -1);
    lua_pop(L, 1);
    count(steps, 1);
    if ((t != LUA_TNUMBER && t != LUA_TSTRING) || (type != LUA_TNONE && t != type))
      return 0;
    type = t;
  }
  return type == LUA_TNUMBER ? 1 : 1 + 2 * (ptrdiff_t)longest;
}


/*
** Does the partition: Pivot P is at the top of the stack.
** precondition: a[lo] <= P == a[up-1] <= a[up],
** so it only needs to do the partition from lo + 1 to up - 2.
** Pos-condition: a[lo .. i - 1] <= a[i] == P <= a[i + 1 .. up]
** returns 'i'.
*/
IdxT partition (Steps *steps, lua_State *L, IdxT lo, IdxT up) {
  IdxT i = lo;  /* will be incremented before first use */
  IdxT j = up - 1;  /* will be decremented before first use */
  /* loop invariant: a[lo .. i] <= P <= a[j .. up] */
  for (;;) {
    /* next loop: repeat ++i while a[i] < P */
    while (geti(L, 1, ++i), sort_comp(steps, L, -1, -2)) {
      if (i == up - 1) [[unlikely]]  /* a[up - 1] < P == a[up - 1] */
        luaL_error(L, "invalid order function for sorting");
      lua_pop(L, 1);  /* remove a[i] */
    }
    /* after the loop, a[i] >= P and a[lo .. i - 1] < P  (a) */
    /* next loop: repeat --j while P < a[j] */
    while (geti(L, 1, --j), sort_comp(steps, L, -3, -1)) {
      if (j < i) [[unlikely]]  /* j <= i - 1 and a[j] > P, contradicts (a) */
        luaL_error(L, "invalid order function for sorting");
      lua_pop(L, 1);  /* remove a[j] */
    }
    /* after the loop, a[j] <= P and a[j + 1 .. up] >= P */
    if (j < i) {  /* no elements out of place? */
      /* a[lo .. i - 1] <= P <= a[j + 1 .. i .. up] */
      lua_pop(L, 1);  /* pop a[j] */
      /* swap pivot (a[up - 1]) with a[i] to satisfy pos-condition */
      set2(L, up - 1, i);
      return i;
    }
    /* otherwise, swap a[i] - a[j] to restore invariant and repeat */
    set2(L, i, j);
  }
}


/*
** Choose an element in the middle (2nd-3th quarters) of [lo,up]
** "randomized" by 'rnd'
*/
IdxT choosePivot (IdxT lo, IdxT up, unsigned int rnd) {
  IdxT r4 = (up - lo) / 4;  /* range/4 */
  IdxT p = (rnd ^ lo ^ up) % (r4 * 2) + (lo + r4);
  return p;
}


/*
** Quicksort algorithm (recursive function)
*/
void auxsort (Steps *steps, lua_State *L, IdxT lo, IdxT up, unsigned rnd) {
  while (lo < up) {  /* loop for tail recursion */
    IdxT p;  /* Pivot index */
    IdxT n;  /* to be used later */
    /* sort elements 'lo', 'p', and 'up' */
    geti(L, 1, lo);
    geti(L, 1, up);
    if (sort_comp(steps, L, -1, -2))  /* a[up] < a[lo]? */
      set2(L, lo, up);  /* swap a[lo] - a[up] */
    else
      lua_pop(L, 2);  /* remove both values */
    if (up - lo == 1)  /* only 2 elements? */
      return;  /* already sorted */
    if (up - lo < RANLIMIT || rnd == 0)  /* small interval or no randomize? */
      p = (lo + up)/2;  /* middle element is a good pivot */
    else  /* for larger intervals, it is worth a random pivot */
      p = choosePivot(lo, up, rnd);
    geti(L, 1, p);
    geti(L, 1, lo);
    if (sort_comp(steps, L, -2, -1))  /* a[p] < a[lo]? */
      set2(L, p, lo);  /* swap a[p] - a[lo] */
    else {
      lua_pop(L, 1);  /* remove a[lo] */
      geti(L, 1, up);
      if (sort_comp(steps, L, -1, -2))  /* a[up] < a[p]? */
        set2(L, p, up);  /* swap a[up] - a[p] */
      else
        lua_pop(L, 2);
    }
    if (up - lo == 2)  /* only 3 elements? */
      return;  /* already sorted */
    geti(L, 1, p);  /* get middle element (Pivot) */
    lua_pushvalue(L, -1);  /* push Pivot */
    geti(L, 1, up - 1);  /* push a[up - 1] */
    set2(L, p, up - 1);  /* swap Pivot (a[p]) with a[up - 1] */
    p = partition(steps, L, lo, up);
    /* a[lo .. p - 1] <= a[p] == P <= a[p + 1 .. up] */
    if (p - lo < up - p) {  /* lower interval is smaller? */
      auxsort(steps, L, lo, p - 1, rnd);  /* call recursively for lower interval */
      n = p - lo;  /* size of smaller interval */
      lo = p + 1;  /* tail call for [p + 1 .. up] (upper interval) */
    }
    else {
      auxsort(steps, L, p + 1, up, rnd);  /* call recursively for upper interval */
      n = up - p;  /* size of smaller interval */
      up = p - 1;  /* tail call for [lo .. p - 1]  (lower interval) */
    }
    if ((up - lo) / 128 > n) /* partition too imbalanced? */
      rnd = luaL_makeseed(L);  /* try a new randomization */
  }  /* tail call auxsort(L, lo, up, rnd) */
}


int sort (lua_State *L) {
  Steps steps = start_steps(L);
  lua_Integer n = aux_getn(L, 1, TAB_RW);
  if (n > 1) {  /* non-trivial interval? */
    luaL_argcheck(L, n < INT_MAX, 1, "array too big");
    if (!lua_isnoneornil(L, 2))  /* is there a 2nd argument? */
      luaL_checktype(L, 2, LUA_TFUNCTION);  /* must be a function */
    lua_settop(L, 2);  /* make sure there are two arguments */
    watch_access(&steps, L, 1);
    if (!lua_isnil(L, 2))  /* a function: count each call, and each call of C at once */
      steps.comparison = lua_iscfunction(L, 2) ? kStepsPerCheckpoint : 1;
    else if (steps.access == 0)
      steps.comparison = uniform_comparison(&steps, L, (IdxT)n);
    auxsort(&steps, L, 1, (IdxT)n, 0);
  }
  return 0;
}

/* }====================================================== */

} // namespace

void replaceTableFunctions(lua_State *L, lua_CFunction checkpoint)
{
    static const luaL_Reg functions[] = {
        {"concat", tconcat},
        {"insert", tinsert},
        {"move", tmove},
        {"remove", tremove},
        {"sort", sort},
        {nullptr, nullptr},
    };
    lua_pushcfunction(L, checkpoint);
    luaL_setfuncs(L, functions, 1);
}

} // namespace lectern::plugins
