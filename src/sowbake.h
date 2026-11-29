/* sowbake.c: DESCENT.SOW from DESCENT.PIG (the model list compiled in). Returns the records written,
   or -1 with a message in err. log (may be NULL) gets a line per model. */
int sow_bake(const char *pig_path, const char *out_path, void (*log)(const char *), char *err, int errlen);
