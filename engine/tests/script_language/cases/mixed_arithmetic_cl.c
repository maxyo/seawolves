// profile: Caribbean Legend
// + - * / between operands of different kinds, as Caribbean Legend's own engine computes them

// x op= y computes in the wider type and converts the result back to the variable's type
int test_compound_keeps_the_variable_type()
{
	int less = 5;
	less -= 0.5;
	int more = 5;
	more *= 1.5;
	int negative = -7;
	negative /= 2.0;
	int joined = 5;
	joined += "3";
	float tail = 1.5;
	tail += "x";
	return less == 4 && less / 3 == 1 && more == 7 && negative == -3 && joined == 53 && joined / 2 == 26 &&
	       tail == 1.5;
}

// an attribute holds text: + appends to it, from the attribute path and from an attribute reference
int test_attribute_compound_appends()
{
	object holder;
	holder.weight = 5;
	holder.weight += 3;
	holder.line = "a";
	holder.line += " " + "b";
	aref tail;
	makearef(tail, holder.line);
	tail += 1.5;
	holder.fresh = "";
	holder.fresh += 7;
	return holder.weight == "53" && holder.line == "a b1.5" && holder.fresh == "7";
}

// a number before an attribute reference takes the attribute's text; an attribute without a value adds nothing
int test_attribute_operand_of_plus()
{
	object holder;
	holder.name = "x";
	holder.group.child = "1";
	aref name;
	makearef(name, holder.name);
	aref group;
	makearef(group, holder.group);
	string after_int = 5 + name;
	string after_float = 0.5 + name;
	string before = name + 5;
	int untouched = 5;
	untouched = untouched + group;
	return after_int == "5x" && after_float == "0.5x" && before == "x5" && holder.name == "x" && untouched == 5 &&
	       (5 + group) / 2 == 2;
}

// - * / with an attribute that holds text are refused; the value is left
// expect-runtime-error: '-' is not defined for int and aref
int fail_number_minus_text_attribute()
{
	object holder;
	holder.count = "4";
	aref count;
	makearef(count, holder.count);
	int value = 10;
	value = value - count;
	return !(value == 10);
}

// expect-runtime-error: '*' is not defined for aref and int
int fail_attribute_compound_multiply()
{
	object holder;
	holder.count = "4";
	holder.count *= 2;
	return !(holder.count == "4");
}

// expect-runtime-error: '-' is not defined for aref
int fail_negated_attribute()
{
	object holder;
	holder.count = "4";
	aref count;
	makearef(count, holder.count);
	string negated = -count;
	return !(holder.count == "4");
}

// expect-runtime-error: '-' is not defined for string and aref
int fail_text_minus_attribute()
{
	object holder;
	holder.name = "x";
	aref name;
	makearef(name, holder.name);
	string text = "a";
	text = text - name;
	return !(text == "a");
}

// expect-runtime-error: '+' is not defined for aref and object
int fail_object_appended_to_attribute()
{
	object holder;
	object other;
	holder.name = "x";
	holder.name += other;
	return !(holder.name == "x");
}
