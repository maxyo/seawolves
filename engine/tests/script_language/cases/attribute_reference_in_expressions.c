// x$aref inside a larger expression: whatever follows the type is an operator, not a name
object points;

float Height(aref place, string name, bool placed)
{
	aref point = placed ? points.(name)$aref : place.locators.(name)$aref;
	if (point is nullptr) return -1.0;
	return float(point.y);
}

int test_reference_chosen_by_condition()
{
	object place;
	points.a.y = 2;
	place.locators.a.y = 5;
	return Height(&place, "a", true) == 2.0 && Height(&place, "a", false) == 5.0 && Height(&place, "b", true) == -1.0;
}

int test_reference_tested_in_place()
{
	points.c.y = 1;
	return !(points.c$aref is nullptr) && points.missing$aref is nullptr;
}
