// profile: Caribbean Legend
// The wide number model (Caribbean Legend's own VM): 64-bit ints, doubles, their text
#define WIDE_DEFINE 4294967297
#define WIDE_HEX 0xFF000000
#define WIDE_HEX_BEYOND_32_BITS 0x1FF000000
#define WIDE_TENTH 0.1
int gWide = 4294967297;
float gTenth = 0.1;
object gHolder = { "tenth" = 0.1 };
int test_ints_are_64_bit()
{
	int big = 2147483647;
	int next = big + 1;
	int product = 65536 * 65536;
	int literal = 8947882016233172933;
	return next == 2147483648 && product == 4294967296 && literal - 8947882016233172932 == 1 && -next == -2147483648;
}

int test_floats_are_doubles()
{
	float sum = 0.0;
	int n;
	for (n = 0; n < 100000; n++)
	{
		sum = sum + 0.01;
	}
	float tenth = 0.1;
	return string(sum) == "999.9999999992356" && string(tenth) == "0.1" && "" + tenth * 3 == "0.30000000000000004";
}

int test_float_text_never_has_an_exponent()
{
	float big = 100000000000000000000.0;
	float small = 0.0000001;
	return string(big) == "100000000000000000000" && string(small) == "0.0000001";
}

int test_text_to_numbers()
{
	return sti("4294967295") == 4294967295 && sti("12abc") == 12 && sti(" 5") == 0 && stf("2.6150221824645996") == 2.6150221824645996;
}

int test_conditions_test_every_bit()
{
	int high = 4294967296;
	float half = 0.5;
	string text = "4294967296";
	int seen = 0;
	if (high) seen++;
	if (half) seen++;
	if (text) seen++;
	return seen == 3;
}

int test_bit_functions_are_64_bit()
{
	return shl(1, 40) == 1099511627776 && argb(255, 0, 0, 0) == 4278190080 && shr(-1099511627776, 40) == -1 && and(4294967297, 4294967296) == 4294967296;
}

// | & << >> ~ |= &= on 64 bits: >> fills with zeros, a count of 64 or more (a negative one too) gives 0
int test_bit_operators_are_64_bit()
{
	int high = 4294967296;
	int joined = high;
	joined |= 1;
	int masked = 8589934591;
	masked &= high;
	int one = 1;
	int minus = -1;
	int sixtyfour = 64;
	return (4278190080 | one) == 4278190081 && (high | one) == 4294967297 && (8589934591 & high) == high && (one << 40) == 1099511627776 && (one << sixtyfour) == 0 && (one << minus) == 0 && (minus >> 60) == 15 && (high >> 32) == 1 && ~high == -4294967297 && joined == 4294967297 && masked == high;
}

// expect-runtime-error: bit operation on a
int fail_bit_operation_on_a_float()
{
	float half = 0.5;
	int result = 1 | half;
	return 0;
}

// a NaN is false for && and || and bool(), as for if (storing it is an error; a 1 here fails the check)
// expect-runtime-error: NAN ERROR
int fail_nan_is_false_in_and_or()
{
	float nan = stf("nan");
	int seen = 0;
	if (nan && 1) seen++;
	if (nan || 0) seen++;
	if (1 && nan) seen++;
	if (0 || nan) seen++;
	if (bool(nan)) seen++;
	return seen != 0;
}

int test_float_attribute_text()
{
	object holder;
	holder.tenth = 0.1;
	holder.third = 1.0 / 3.0;
	return holder.tenth == "0.1" && holder.third == "0.3333333333333333";
}

int test_power()
{
	float two = 2.0;
	return two ^ 3 == 8.0 && 2 ^ 40 == 1099511627776 && 4 ^ -1 == 1 && 4 ^ -2 == 0;
}

int test_index_and_size_beyond_int32_is_refused_elsewhere()
{
	int values[3];
	int at = 4294967297;
	values[2] = at;
	return values[2] == 4294967297;
}

int test_divide_by_minus_one()
{
	int seven = 7;
	int big = 4294967296;
	return seven / -1 == -7 && big / -1 == -4294967296;
}

int test_not_of_a_float()
{
	float half = 0.5;
	float zero = 0.0;
	return !half == 0 && !zero == 1;
}

// !NaN is 1 (storing it is an error; a 1 here fails the check)
// expect-runtime-error: NAN ERROR
int fail_not_of_nan()
{
	float nan = stf("nan");
	return !nan != 1;
}

int test_abs_sqr_rand_read_wide()
{
	int seen = 0;
	for (int n = 0; n < 8; n++)
	{
		if (Rand(4294967296) != 0) seen++;
	}
	return abs(-4294967296) == 4294967296 && string(abs(-0.1)) == "0.1" && sqr(3000000000) == 9000000000000000000 && string(sqr(0.1)) == "0.010000000000000002" && seen > 0;
}

int test_math_functions_are_double()
{
	return string(sqrt(2.0)) == "1.4142135623730951" && sqrt(4294967312) == 65536 && string(sin(1.0)) == "0.8414709848078965" && string(cos(1)) == "0.5403023058681398" && string(tan(1.0)) == "1.5574077246549023" && string(atan(1.0)) == "0.7853981633974483" && string(atan2(1.0, 2.0)) == "0.4636476090008061" && string(asin(1)) == "1.5707963267948966" && string(acos(-1.0)) == "3.141592653589793";
}

int test_pow_of_doubles_rounded_to_float32()
{
	float e = Pow(1.0000001, 10000000.0);
	return string(Pow(2.0, 0.5)) == "1.4142135381698608" && e > 2.718 && e < 2.719;
}

int test_text_functions_read_wide()
{
	return string(stf("0.1")) == "0.1" && MakeFloat(4294967297) == 4294967297.0 && fts(0.1, 20) == "0.10000000000000000555";
}

int Wide(int value = 4294967297, float tenth = 0.1)
{
	if (value == 4294967297 && string(tenth) == "0.1") return 1;
	return 0;
}

int test_defaults_globals_defines_literals()
{
	object holder = { tenth = 0.1 };
	return Wide() && gWide == 4294967297 && string(gTenth) == "0.1" && WIDE_DEFINE == 4294967297 && WIDE_HEX == 4278190080 && WIDE_HEX_BEYOND_32_BITS == 8573157376 && gHolder.tenth == "0.1" && string(WIDE_TENTH) == "0.1" && holder.tenth == "0.1" && 18446744073709551615 == -1 && 18446744073709551616 == 0;
}

// expect-runtime-error: Negative func 'sqrt' argument
int fail_sqrt_of_nan()
{
	float nan = stf("nan");
	float root = sqrt(nan);
	return 0;
}

// expect-runtime-error: Negative func 'sqrt' argument
int fail_sqrt_of_a_negative_int()
{
	int root = sqrt(-4);
	return 0;
}

// expect-runtime-error: Illegal func 'asin' argument
int fail_asin_beyond_one()
{
	float angle = asin(2.0);
	return 0;
}

// expect-runtime-error: Divide by zero
int fail_zero_to_a_power_below_minus_one()
{
	int zero = 0;
	int result = zero ^ -2;
	return 0;
}

// expect-runtime-error: Divide by zero
int fail_divide_by_nan()
{
	float nan = stf("nan");
	float result = 5.0 / nan;
	return 0;
}

// expect-runtime-error: Divide by zero
int fail_int_modulo_a_float_below_one()
{
	int result = 7 % 0.5;
	return 0;
}

// expect-runtime-error: array index or size 4294967297 is out of range
int fail_index_beyond_int32()
{
	int values[3];
	int at = 4294967297;
	int read = values[at];
	return 0;
}
