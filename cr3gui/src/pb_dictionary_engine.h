#ifndef CR3_PB_DICTIONARY_ENGINE_H
#define CR3_PB_DICTIONARY_ENGINE_H
#include "stardict.h"
char **pbEnumDictionaries();
std::string pbDictionarySourceId(const char *name);
bool pbOpenDictionary(const char *name, bool cache = false);
void pbCloseDictionary();
void pbClearDictionaryCache();
int pbLookupWordExact(char *query,char **word,char **translation);
int pbLookupWord(char *query,char **word,char **translation);
int pbLookupNext(char **word,char **translation);
int pbLookupPrevious(char **word,char **translation);
bool pbUsingStarDict();
int pbLookupStarDict(const char *query, char **word, char **translation,
                     std::vector<stardict::Suggestion> &suggestions, unsigned limit);
#endif
