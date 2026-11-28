// profile: Caribbean Legend
// a ref bound to an array of references is not null, whatever its elements refer to (Caribbean Legend's weather
// refuses its hour table when it compares the table with nullptr)
ref grid[];

bool IsNull(ref rows)
{
	return rows == nullptr;
}

bool RowIsNull(ref rows, int h)
{
	return rows[h] == nullptr;
}

int test_ref_to_array_of_refs_is_not_null()
{
	@grid = 2;
	grid[0] = new string[3];
	return !IsNull(&grid) && !RowIsNull(&grid, 0) && RowIsNull(&grid, 1);
}
