// aref x = &object (in a declaration or an assignment): x names the object's root attribute
object registry;

int test_declaration()
{
	DeleteAttribute(&registry, "");
	registry.one = "1";
	registry.two = "2";
	aref listing = &registry;
	int listed = 0;
	for (string id, aref entry: listing) listed++;
	return GetAttributesNum(listing) == 2 && listed == 2;
}

int test_assignment_writes_the_object()
{
	DeleteAttribute(&registry, "");
	aref root;
	root = &registry;
	root.added = "yes";
	return registry.added == "yes";
}
