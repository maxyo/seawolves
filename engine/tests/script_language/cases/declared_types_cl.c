// profile: Caribbean Legend
// An argument and a returned value take the declared int, float or string type, as an assignment does
string decltype_kind;
void decltype_take_int(int n) { decltype_kind = "" + (n + 1); }
void decltype_take_float(float f) { decltype_kind = "" + (f + 1); }
void decltype_take_text(string s) { decltype_kind = s + 1; }
void decltype_add(ref target, int n) { target = target + n; }
int decltype_return_attribute() { object holder; holder.value = "7"; return holder.value; }
string decltype_return_number() { return 5; }

int test_attribute_argument_is_a_number()
{
	object holder;
	holder.count = 1;
	holder.ratio = "1.5";
	decltype_take_int(holder.count);
	string from_attribute = decltype_kind;
	aref count;
	makearef(count, holder.count);
	decltype_take_int(count);
	string from_aref = decltype_kind;
	decltype_take_float(holder.ratio);
	string from_float_attribute = decltype_kind;
	holder.call := &decltype_take_int;
	holder.call(holder.count);
	return from_attribute == "2" && from_aref == "2" && from_float_attribute == "2.5" && decltype_kind == "2";
}

int test_arguments_convert_between_numbers_and_text()
{
	float fraction = 2.75;
	decltype_take_int(fraction);
	string truncated = decltype_kind;
	decltype_take_int("3x");
	string prefix = decltype_kind;
	decltype_take_text(4);
	string text = decltype_kind;
	int total = 5;
	decltype_add(&total, 2);
	float kept = 2.5;
	ref through;
	makeref(through, kept);
	decltype_take_int(through);
	return truncated == "3" && prefix == "4" && text == "41" && total == 7 && decltype_kind == "3" && kept == 2.5;
}

int test_return_takes_the_declared_type()
{
	return decltype_return_attribute() + 1 == 8 && decltype_return_number() + 1 == "51";
}
