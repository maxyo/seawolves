// The narrow model (To Each His Own) passes and returns a value with its own type, as the original engine did
string decltype_kind;
void decltype_take_int(int n) { decltype_kind = "" + (n + 1); }

int test_attribute_argument_keeps_its_text()
{
	object holder;
	holder.count = 1;
	decltype_take_int(holder.count);
	return decltype_kind == "11";
}

