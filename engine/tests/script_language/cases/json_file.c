// LoadJsonFile reads a file of the game's folder; a missing file is a null reference.
native ref LoadJsonFile(string path);

int test_file_of_the_game()
{
	ref scheme = LoadJsonFile("json_file.json");
	if (scheme is nullptr) return false;
	return scheme.names.english == "Seasoned Pepper" && scheme.count$int(0) == 3 && scheme.colors == "[1,2]";
}

int test_missing_file()
{
	ref scheme = LoadJsonFile("no_such_file.json");
	return scheme is nullptr;
}
