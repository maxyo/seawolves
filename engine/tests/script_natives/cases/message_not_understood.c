// A message its receiver reads in another layout (the ScriptCheckAnswers entity of the script check reads a number
// first) is a script error naming the receiver and the format; the script goes on, its answer is 0. A fail_ function
// returns 1 only when something else happened.
object answers;

// expect-runtime-error: receiver=ScriptCheckAnswers
int fail_text_where_a_number_is_read()
{
	int kept = 7;
	CreateEntity(&answers, "ScriptCheckAnswers");
	int answer = SendMessage(&answers, "sl", "Unknown", 5);
	if (answer != 0 || kept != 7) return 1;
	if (SendMessage(&answers, "ll", 3, 12) != 12) return 1;
	return 0;
}

// expect-runtime-error: format='l'
int fail_value_missing()
{
	CreateEntity(&answers, "ScriptCheckAnswers");
	if (SendMessage(&answers, "l", 3) != 0) return 1;
	return 0;
}
