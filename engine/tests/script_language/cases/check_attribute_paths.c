// CheckAttribute of a constant path: every name of it is looked up under the attribute the one before found
object gHolder;

int Has(ref holder)
{
	int found = 0;
	if (CheckAttribute(holder, "ship")) found = found + 1;
	if (CheckAttribute(holder, "ship.cargo")) found = found + 10;
	if (CheckAttribute(holder, "ship.cargo.goods")) found = found + 100;
	if (CheckAttribute(holder, "goods")) found = found + 1000;
	return found;
}

int test_the_tree_changes_between_calls()
{
	object holder;
	int empty = Has(&holder);
	holder.ship = "x";
	int ship = Has(&holder);
	holder.ship.cargo.goods = 5;
	int goods = Has(&holder);
	DeleteAttribute(&holder, "ship.cargo");
	int without = Has(&holder);
	holder.goods = 1;
	return empty == 0 && ship == 1 && goods == 111 && without == 1 && Has(&holder) == 1001;
}

int test_another_object_and_an_aref()
{
	object holder;
	holder.a.ship.cargo = 1;
	gHolder.ship.cargo.goods = 1;
	aref inner = &holder.a;
	return Has(&gHolder) == 111 && Has(&holder) == 0 && CheckAttribute(inner, "ship.cargo") &&
		!CheckAttribute(inner, "a.ship.cargo") && CheckAttribute(&holder, "a.ship.cargo");
}

int test_case_and_empty_values()
{
	object holder;
	holder.Ship.Cargo = "";
	return CheckAttribute(&holder, "ship.CARGO") && !CheckAttribute(&holder, "ship.CARG");
}

int test_paths_with_empty_names()
{
	object holder;
	holder.ship.cargo = 1;
	return CheckAttribute(&holder, "ship.") && !CheckAttribute(&holder, ".ship") && !CheckAttribute(&holder, "ship..cargo");
}
