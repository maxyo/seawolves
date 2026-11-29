// & | ~ << >> and |=
int test_bitwise()
{
	int flags = 1 | 4;
	int masked = flags & ~4;
	int shifted = (3 << 4) + (256 >> 2);
	return flags == 5 && masked == 1 && shifted == 112;
}

// 32 bits: >> fills with zeros, a count of 32 or more (a negative one too) gives 0, a float operand is truncated
int test_bitwise_edges()
{
	int one = 1;
	int minus = -1;
	int thirtytwo = 32;
	float half = 2.5;
	return (one << thirtytwo) == 0 && (one << minus) == 0 && (minus >> 28) == 15 && ~0 == -1 && (one << 31) == -2147483648 && (half | one) == 3;
}

int test_or_assign()
{
	int state = 2;
	state |= 8;
	return state == 10;
}

// the internal functions shl, shr, and, or take ints only
int test_bit_functions()
{
	return shl(3, 4) == 48 && shr(-256, 2) == -64 && and(12, 10) == 8 && or(12, 10) == 14;
}

// expect-runtime-error: or: an argument is not an int
int fail_or_of_a_float()
{
	float half = 0.5;
	int result = or(1, half);
	return 0;
}

// expect-runtime-error: shl: an argument is not an int
int fail_shl_by_a_float()
{
	int result = shl(1, 2.0);
	return 0;
}
