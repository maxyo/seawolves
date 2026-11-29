// profile: Caribbean Legend
// An entity's message answers as the scripts read them with 64-bit ints (the engine's ScriptCheckAnswers entity of
// the script check), as messages answer and as attributes the engine writes: a signed "none" stays -1, an unsigned
// 32-bit value stays itself.
object answers;

int test_signed_none()
{
	CreateEntity(&answers, "ScriptCheckAnswers");
	return SendMessage(&answers, "l", 1) == -1;
}

int test_unsigned_value()
{
	CreateEntity(&answers, "ScriptCheckAnswers");
	return SendMessage(&answers, "l", 2) == 4294967295;
}

int test_negative_argument()
{
	CreateEntity(&answers, "ScriptCheckAnswers");
	return SendMessage(&answers, "ll", 3, -7) == -7;
}

int test_signed_attribute()
{
	CreateEntity(&answers, "ScriptCheckAnswers");
	SendMessage(&answers, "l", 4);
	return sti(answers.signed) == -1;
}

int test_unsigned_attribute()
{
	CreateEntity(&answers, "ScriptCheckAnswers");
	SendMessage(&answers, "l", 5);
	return sti(answers.unsigned) == 4294967295;
}
