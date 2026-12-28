#ifndef EP_SMALL_MATH_H
#define EP_SMALL_MATH_H
/* Products and quotients of numbers with 16 bits. A 386 does each with one instruction, but compiled C for 16-bit DOS calls a
   function with a few dozen. The C here is for other systems, and says exactly what the assembly does. */
#include <stdint.h>

#ifdef __WATCOMC__
/* first * second, with all 32 bits. */
int32_t product_of(int first, int second);
#pragma aux product_of = "imul dx" parm [ax] [dx] value [dx ax];
/* The quotient must fit in 16 bits. */
int quotient_of(int32_t number, int divisor);
#pragma aux quotient_of = "idiv bx" parm [dx ax] [bx] value [ax] modify [dx];
/* first * second / divisor for numbers without a sign; the quotient must fit as well. */
unsigned part_of_product(unsigned first, unsigned second, unsigned divisor);
#pragma aux part_of_product = "mul dx" "div bx" parm [ax] [dx] [bx] value [ax] modify [dx];
unsigned rest_of_product(unsigned first, unsigned second, unsigned divisor);
#pragma aux rest_of_product = "mul dx" "div bx" parm [ax] [dx] [bx] value [dx] modify [ax];
#else
static inline int32_t product_of(int first, int second) { return (int32_t)first * second; }
static inline int quotient_of(int32_t number, int divisor) { return (int)(number / divisor); }
static inline unsigned part_of_product(unsigned first, unsigned second, unsigned divisor) { return first * second / divisor; }
static inline unsigned rest_of_product(unsigned first, unsigned second, unsigned divisor) { return first * second % divisor; }
#endif
#endif
