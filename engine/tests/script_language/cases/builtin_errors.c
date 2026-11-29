// A built-in that refuses its arguments reports it and gives its type's zero: the stack under it stays the caller's
// expect-runtime-error: Illegal func 'asin' argument
int fail_refused_math_function()
{
	int kept = 7;
	float angle = 1.0;
	angle = asin(2.0);
	asin(3.0);
	float sum = 1.5 + asin(2.0);
	return !(angle == 0.0 && sum == 1.5 && kept == 7);
}

// a built-in whose result type follows its argument gives an int 0
// expect-runtime-error: Invalid func 'abs' argument
int fail_refused_argument_type()
{
	int kept = 7;
	int value = abs("text") + 1;
	abs("text");
	return !(value == 1 && kept == 7);
}
