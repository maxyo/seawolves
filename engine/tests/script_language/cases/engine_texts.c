// A text the engine reads, expanded outside the natives (storm::texts::ExpandTemplate): the scripts' player is read
// and an invented script function is called, as for DLGO without a context.
// profile: Caribbean Legend
#libriary "script_check_test_library"

native string ScriptCheckEngineExpand(string text);

object hero;
ref pchar;

string Shout(string word)
{
	return word + "!";
}

int test_engine_expand()
{
	pchar = &hero;
	hero.name = "Charles";
	return ScriptCheckEngineExpand("player:name") == "Charles" && ScriptCheckEngineExpand("call1:Shout:ahoy") == "ahoy!" &&
	       ScriptCheckEngineExpand("context:name") == "<none>" && ScriptCheckEngineExpand("plain text") == "plain text";
}
