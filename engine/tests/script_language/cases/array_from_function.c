// an array a function returns, assigned to an array declared without a size and to an existing array of another size
string []Words(int count)
{
	if (count == 3)
		return {"one", "two", "three"};
	return {"alpha", "beta"};
}

int test_declared_without_size()
{
	string words[] = Words(2);
	return GetArraySize(&words) == 2 && words[0] == "alpha" && words[1] == "beta";
}

int test_existing_array_takes_its_size()
{
	string words[] = Words(3);
	words = Words(2);
	string more[1];
	more = Words(3);
	return GetArraySize(&words) == 2 && words[1] == "beta" && GetArraySize(&more) == 3 && more[2] == "three";
}

int test_function_defined_later()
{
	switch ("aim")
	{
		case "aim":
			string pair[] = LaterPair();
			string second = pair[1];
		break;
	}
	return second == "cam_r";
}

string []LaterPair()
{
	string side = "cannonr";
	return {side, "cam_" + side[-1 .. ]};
}
