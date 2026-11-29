// The narrow model (To Each His Own) refuses a number assigned to an aref, as it always did
// expect-runtime-error: Invalid conversation: int to aref
int fail_number_to_aref()
{
	object holder;
	holder.power = "1";
	aref power;
	makearef(power, holder.power);
	power = 5;
	return !(holder.power == "1");
}
