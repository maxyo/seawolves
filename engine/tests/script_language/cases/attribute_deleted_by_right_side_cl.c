// profile: Caribbean Legend
// The attribute an assignment writes, deleted while its right side is computed: refused, nothing written
object deleted_target;
int deleted_drop() { DeleteAttribute(&deleted_target, "b"); return 3; }

// expect-runtime-error: the attribute assigned to was deleted while its value was computed
int fail_compound()
{
	deleted_target.b := 10;
	deleted_target.b += deleted_drop();
	return !CheckAttribute(&deleted_target, "b");
}

// expect-runtime-error: the attribute assigned to was deleted while its value was computed
int fail_assign()
{
	deleted_target.b = "1";
	deleted_target.b = deleted_drop();
	return !CheckAttribute(&deleted_target, "b");
}

// expect-runtime-error: the attribute assigned to was deleted while its value was computed
int fail_hold()
{
	deleted_target.b := 1;
	deleted_target.b := deleted_drop();
	return !CheckAttribute(&deleted_target, "b");
}
