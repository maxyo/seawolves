// a.(v) = x where v holds a number: the attribute named by its digits, as reading a.(v) names it
object colony;

int test_number_names_the_attribute()
{
	int captains = 3;
	colony.caps.(captains) = "Hans";
	captains--;
	colony.caps.(captains) = "Piet";
	return colony.caps.3 == "Hans" && colony.caps.2 == "Piet";
}

int test_through_a_reference()
{
	ref owner = &colony;
	int slot = 7;
	owner.caps.(slot) = "Jan";
	return colony.caps.7 == "Jan";
}
