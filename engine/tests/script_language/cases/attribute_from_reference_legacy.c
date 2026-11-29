// The narrow model (To Each His Own) takes a referenced number's value when the reference is assigned to an
// attribute, as the wide one does: the variable keeps its type, the attribute gets the number's text
object attrfromref_holder;
void attrfromref_store(ref number, ref whole)
{
	attrfromref_holder.speed = number;
	attrfromref_holder.count = whole;
}

int test_referenced_variable_keeps_its_type()
{
	float speed = 1.5;
	int count = 7;
	attrfromref_store(&speed, &count);
	return count + 1 == 8 && speed + 1 == 2.5 && attrfromref_holder.count == "7" &&
	       attrfromref_holder.speed == "1.5000000";
}
