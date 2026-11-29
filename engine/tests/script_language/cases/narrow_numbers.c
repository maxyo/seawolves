// The narrow number model (To Each His Own): 32-bit ints that wrap, floats rounded to float32 at every operation
int test_int_wraps()
{
	int big = 2147483647;
	int next = big + 1;
	int low = -2147483647 - 1;
	int product = 65536 * 65536;
	int counter = big;
	counter++;
	return next < 0 && next == low && low - 1 == big && product == 0 && counter == low && -low == low;
}

int test_int_division_truncates()
{
	return 7 / 2 == 3 && -7 / 2 == -3 && -7 % 3 == -1 && 7 % -3 == 1;
}

int test_float32_accumulates()
{
	float sum = 0.0;
	int n;
	for (n = 0; n < 100000; n++)
	{
		sum = sum + 0.01;
	}
	// every step rounded to float32 (1000.6650390625); doubles would end at 999.99999999924
	return string(sum) == "1000.665039";
}

int test_float32_steps()
{
	float big = 16777216.0;
	float step = big + 1.0;
	float tiny = 1.0 + 0.000000059604645;
	tiny = tiny + 0.000000059604645;
	return step == big && tiny == 1.0;
}

// the int becomes a float32 first: 16777217 is 16777216 there
int test_int_meets_float()
{
	int odd = 16777217;
	float sum = odd + 1.0;
	return odd == 16777216.0 && sum == 16777216.0 && odd * 0.5 == 8388608.0 && 7 / 2.0 == 3.5 && 7.5 % 2 == 3.0;
}

int test_float_to_int_truncates()
{
	float value = -2.75;
	return makeint(value) == -2 && int(2.75) == 2;
}

// the error is reported and the left operand kept (a result other than 5 returns 1: a failure)
// expect-runtime-error: RUNTIME ERROR in narrow_numbers.c(58): Divide by zero
int fail_int_divide_by_zero()
{
	int zero = 0;
	int result = 5 / zero;
	return result != 5;
}

// expect-runtime-error: RUNTIME ERROR in narrow_numbers.c(66): Divide by zero
int fail_float_divide_by_zero()
{
	float zero = 0.0;
	float result = 5.0 / zero;
	return result != 5.0;
}

int test_number_text()
{
	float tenth = 0.1;
	int negative = -5;
	return string(tenth) == "0.1000000015" && "x" + tenth == "x0.1" && string(negative) == "-5"
		&& string(16777216.0) == "16777216" && "n" + negative == "n-5";
}

int test_text_number()
{
	return int("12abc") == 12 && int("2147483648") == 0 && int("-2147483648") == -2147483647 - 1
		&& float("0.1") == 0.1 && float("1e40") > 300000000000000000000000000000000000000.0;
}

object numbers;

int test_attribute_number_text()
{
	numbers.tenth = 0.1;
	numbers.count = 7;
	numbers.colour = "4294967295";
	int colour = numbers.colour;
	float tenth = stf(numbers.tenth);
	// text beyond int32 does not convert: 0
	return numbers.tenth == "0.1000000" && numbers.count == "7" && tenth == 0.1 && colour == 0
		&& sti(numbers.colour) == 0;
}
int test_float32_every_operation()
{
	float tenth = 0.1;
	float three = 3.0;
	int count = 3;
	// in doubles: 0.3000000045, 0.03333333383, -0.2000000104, 0.01000000030
	return string(tenth * three) == "0.3000000119" && string(tenth / three) == "0.03333333507"
		&& string(tenth - 0.3) == "-0.2000000179" && string(tenth ^ 2) == "0.01000000071"
		&& string(count * tenth) == "0.3000000119";
}

// the float on the left: the int still becomes a float32 first
int test_float_meets_int()
{
	float big = 16777216.0;
	float one = 1.0;
	int odd = 16777217;
	return big == odd && !(big < odd) && !(odd > big) && big >= odd && one + odd == 16777216.0 && big - odd == 0.0;
}

int test_int_edges()
{
	int low = -2147483647 - 1;
	low--;
	// the float divisor is floored, not truncated: -3
	return low == 2147483647 && 46341 ^ 2 == -2147479015 && 8 % -2.5 == 2;
}

int test_float_to_int_stays_int32()
{
	float big = 3000000000.0;
	int converted = makeint(big);
	// the value is the platform's (x86 the lowest int, arm64 the highest); only the width is the model's
	return converted == -2147483647 - 1 || converted == 2147483647;
}

// expect-runtime-error: Divide by zero
int fail_int_modulo_a_float_below_one()
{
	int result = 7 % 0.5;
	return 0;
}

// !x of a float tests the float converted to an int: !0.5 is 1
int test_not_of_a_float_truncates()
{
	float half = 0.5;
	return !half == 1;
}

// a text meets an int as an int: "50.5" is 50
int test_text_meets_int_as_int()
{
	string half = "50.5";
	return !(half > 50) && half == 50;
}

// a float operand of && and || and bool() is true when it is not zero: it is not truncated to an int first
int test_float_truth_is_not_truncated()
{
	float half = 0.5;
	return (half && 1) == 1 && (0 || half) == 1 && bool(half);
}
