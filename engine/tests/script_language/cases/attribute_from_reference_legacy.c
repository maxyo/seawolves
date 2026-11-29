// The narrow model (To Each His Own) converts the referenced variable itself when a reference is assigned to an
// attribute, as the original engine did: the variable becomes text
void attrfromref_store(ref number, ref whole)
{
	object holder;
	holder.speed = number;
	holder.count = whole;
}

int test_referenced_variable_becomes_text()
{
	float speed = 1.5;
	int count = 7;
	attrfromref_store(&speed, &count);
	return count + 1 == "71" && speed + 1 == "1.51";
}
