// An arithmetic operation the VM has no rule for its operands reports it and leaves the value
// expect-runtime-error: '-' is not defined for int and string
int fail_int_minus_text()
{
	int value = 5;
	value = value - "x";
	return !(value == 5);
}
