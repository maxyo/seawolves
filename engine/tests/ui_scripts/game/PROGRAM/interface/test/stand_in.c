// Its function answers the program's calls of KeyName, and asks the program's own for what it does not know.
string TestButtonName(string control, string group = "land")
{
	if (control == "fire") return "the button " + group;
	return "no button, " + KeyName(control, group);
}
