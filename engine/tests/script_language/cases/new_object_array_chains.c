// profile: Caribbean Legend
// r[i].name where r refers to an array of objects made by new: the attribute of that element
aref crew;

int test_attribute_of_an_element()
{
	ref objs = new object[2];
	objs[1].crew.boatswain = "Hans";
	return objs[1].crew.boatswain == "Hans";
}

int test_aref_to_an_element_attribute()
{
	ref objs = new object[2];
	objs[1].crew.boatswain = "Hans";
	makearef(crew, objs[1].crew);
	return crew.boatswain == "Hans";
}
