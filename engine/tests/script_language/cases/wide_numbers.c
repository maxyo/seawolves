// profile: Caribbean Legend
// The wide number model (Caribbean Legend's own VM): 64-bit ints, doubles, their text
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
	int seen = 0;
	if (high) seen++;
	if (half) seen++;
	return seen == 2;
}

int test_bit_functions_are_64_bit()
{
	return shl(1, 40) == 1099511627776 && argb(255, 0, 0, 0) == 4278190080 && shr(-1099511627776, 40) == -1 && and(4294967297, 4294967296) == 4294967296;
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
