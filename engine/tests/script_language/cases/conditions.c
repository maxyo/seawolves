// A condition whose value does not convert to a number is an error and false, whatever the condition before it was
// expect-runtime-error: condition is not a number
int fail_condition_without_a_number()
{
	object holder;
	int taken = 0;
	int yes = 1;
	if (yes) taken = 0;
	if (holder) taken++;
	if (yes) taken = taken;
	if (holder || 0) taken++;
	if (yes) taken = taken;
	while (holder)
	{
		taken++;
		break;
	}
	return taken != 0;
}
