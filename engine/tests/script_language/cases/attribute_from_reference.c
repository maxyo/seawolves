// profile: Caribbean Legend
// A reference assigned to an attribute gives the attribute the referenced value's text; the variable keeps its type
void attrfromref_store(ref number, ref whole)
{
	object holder;
	holder.speed = number;
	holder.count = whole;
	number *= 2.0;
}

int test_referenced_variable_keeps_its_type()
{
	float speed = 1.5;
	int count = 7;
	attrfromref_store(&speed, &count);
	return speed / 3.0 == 1.0 && count / 7 == 1;
}
