// profile: Caribbean Legend
// A number or text assigned to an aref writes the attribute it names; `:=` makes the attribute hold the value
int test_value_written_to_the_attribute()
{
	object holder;
	holder.power = "1";
	holder.share = "1";
	holder.label = "1";
	aref power;
	makearef(power, holder.power);
	power = 5;
	aref share;
	makearef(share, holder.share);
	share = 0.25;
	aref label;
	makearef(label, holder.label);
	label = "first";
	aref kept;
	makearef(kept, holder.kept);
	kept := 7;
	return holder.power + 1 == "51" && holder.share == "0.25" && holder.label == "first" && holder.kept + 1 == 8;
}

// expect-runtime-error: a value assigned to an aref that names no attribute
int fail_unset_aref()
{
	aref nothing;
	nothing = 5;
	return 0;
}
