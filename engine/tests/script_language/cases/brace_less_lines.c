// a runtime error in the statement of an if or an else without braces names that statement's line, with a comment
// ending the if's line and the else after a braced block

// expect-runtime-error: RUNTIME ERROR in brace_less_lines.c(13): invalid index 7
int fail_unbraced_if_names_its_statement()
{
	int values[2];
	int at = 7;
	int value = 0;
	if (at > 1)
	{
		if (at > 2) // a comment ends the if's line
			value = values[at];
	}
	else
		value = 1;
	return value;
}

// expect-runtime-error: RUNTIME ERROR in brace_less_lines.c(30): invalid index 7
int fail_unbraced_else_names_its_statement()
{
	int values[2];
	int at = 7;
	int value = 0;
	if (at < 0)
	{
	}
	else
		value = values[at];
	return value;
}
