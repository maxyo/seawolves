// + - * / between operands of different kinds in the narrow model (To Each His Own): the rules it always had

// x op= y leaves the variable with the result's type
int test_compound_takes_the_result_type()
{
	int less = 5;
	less -= 0.5;
	int joined = 5;
	joined += "3";
	return less == 4.5 && joined == "53";
}

// an attribute reference is no operand of + beside a number
// expect-runtime-error: '+' is not defined for int and aref
int fail_number_plus_attribute()
{
	object holder;
	holder.name = "x";
	aref name;
	makearef(name, holder.name);
	int value = 5;
	value = value + name;
	return !(value == 5);
}

// nor is an attribute the target of a compound assignment
// expect-runtime-error: '+' is not defined for aref and int
int fail_attribute_compound()
{
	object holder;
	holder.weight = 5;
	holder.weight += 3;
	return !(holder.weight == "5");
}

// expect-runtime-error: '+' is not defined for string and object
int fail_text_plus_object()
{
	object other;
	string text = "a";
	text = text + other;
	return !(text == "a");
}

// text + an attribute reference appends the attribute's text
int test_text_plus_attribute()
{
	object holder;
	holder.name = "x";
	aref name;
	makearef(name, holder.name);
	string text = "a";
	text = text + name;
	return text == "ax";
}
