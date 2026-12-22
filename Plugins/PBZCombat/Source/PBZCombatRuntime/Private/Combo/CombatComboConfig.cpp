#include "Combo/CombatComboConfig.h"
#include "CombatTags.h"
#include "Data/CombatAbilityDefinition.h"
#include "Engine/DataTable.h"

UCombatAbilityDefinition* UCombatAbilityRegistry::FindDefinition(FGameplayTag AbilityTag) const
{
	if (!AbilityTag.IsValid())
	{
		return nullptr;
	}
	for (const FCombatAbilityRegistryEntry& Entry : Entries)
	{
		if (Entry.AbilityTag == AbilityTag)
		{
			return Entry.AbilityDefinition.Get();
		}
	}
	return nullptr;
}

bool UCombatAbilityRegistry::ValidateRegistry(TArray<FString>& OutErrors) const
{
	const int32 InitialCount = OutErrors.Num();
	TSet<FGameplayTag> SeenTags;

	for (int32 i = 0; i < Entries.Num(); ++i)
	{
		const FCombatAbilityRegistryEntry& Entry = Entries[i];
		if (!Entry.AbilityTag.IsValid())
		{
			OutErrors.Add(FString::Printf(TEXT("Registry[%d]: AbilityTag is invalid."), i));
			continue;
		}
		if (SeenTags.Contains(Entry.AbilityTag))
		{
			OutErrors.Add(FString::Printf(TEXT("Registry[%d]: Duplicate AbilityTag '%s'."),
				i, *Entry.AbilityTag.ToString()));
		}
		SeenTags.Add(Entry.AbilityTag);

		if (!Entry.AbilityDefinition)
		{
			OutErrors.Add(FString::Printf(TEXT("Registry[%d] '%s': AbilityDefinition is null."),
				i, *Entry.AbilityTag.ToString()));
		}
		else
		{
			Entry.AbilityDefinition->ValidateDefinition(OutErrors);
		}
	}

	return OutErrors.Num() == InitialCount;
}

UCombatComboConfig::UCombatComboConfig()
{
	EntryComboTag = PBZCombatTags::Combo_Node_Entry;
	PreinputWindowTag = PBZCombatTags::Combo_Window_Preinput;
}

const FCombatComboNodeRow* UCombatComboConfig::FindNodeRow(FGameplayTag ComboTag) const
{
	if (!NodesTable || !ComboTag.IsValid())
	{
		return nullptr;
	}

	TArray<FCombatComboNodeRow*> AllRows;
	NodesTable->GetAllRows<FCombatComboNodeRow>(TEXT("UCombatComboConfig::FindNodeRow"), AllRows);
	for (const FCombatComboNodeRow* Row : AllRows)
	{
		if (Row && Row->ComboTag == ComboTag)
		{
			return Row;
		}
	}
	return nullptr;
}

bool UCombatComboConfig::ValidateComboConfig(TArray<FString>& OutErrors) const
{
	const int32 InitialCount = OutErrors.Num();

	if (!NodesTable)
	{
		OutErrors.Add(TEXT("ComboConfig: NodesTable (DT_ComboDefinitions) is null."));
	}
	else if (NodesTable->GetRowStruct() != FCombatComboNodeRow::StaticStruct())
	{
		OutErrors.Add(TEXT("ComboConfig: NodesTable RowStruct is not FCombatComboNodeRow."));
	}

	if (!AbilityRegistry)
	{
		OutErrors.Add(TEXT("ComboConfig: AbilityRegistry (DA_AbilityRegistry) is null."));
	}
	else
	{
		AbilityRegistry->ValidateRegistry(OutErrors);
	}

	if (!EntryComboTag.IsValid())
	{
		OutErrors.Add(TEXT("ComboConfig: EntryComboTag is invalid."));
	}

	if (NodesTable && NodesTable->GetRowStruct() == FCombatComboNodeRow::StaticStruct())
	{
		TArray<FCombatComboNodeRow*> AllRows;
		NodesTable->GetAllRows<FCombatComboNodeRow>(TEXT("ValidateComboConfig"), AllRows);

		TSet<FGameplayTag> DefinedNodes;
		for (const FCombatComboNodeRow* Row : AllRows)
		{
			if (!Row)
			{
				continue;
			}
			if (!Row->ComboTag.IsValid())
			{
				OutErrors.Add(TEXT("NodesTable: Found row with invalid ComboTag."));
				continue;
			}
			if (DefinedNodes.Contains(Row->ComboTag))
			{
				OutErrors.Add(FString::Printf(TEXT("NodesTable: Duplicate ComboTag '%s'."), *Row->ComboTag.ToString()));
			}
			DefinedNodes.Add(Row->ComboTag);
		}

		if (EntryComboTag.IsValid() && !DefinedNodes.Contains(EntryComboTag))
		{
			OutErrors.Add(FString::Printf(TEXT("NodesTable: Missing EntryComboTag '%s'."), *EntryComboTag.ToString()));
		}

		for (const FCombatComboNodeRow* Row : AllRows)
		{
			if (!Row)
			{
				continue;
			}
			if (Row->AbilityTag.IsValid() && AbilityRegistry && !AbilityRegistry->FindDefinition(Row->AbilityTag))
			{
				OutErrors.Add(FString::Printf(TEXT("Node '%s': AbilityTag '%s' not found in AbilityRegistry."),
					*Row->ComboTag.ToString(), *Row->AbilityTag.ToString()));
			}
			for (int32 i = 0; i < Row->Transitions.Num(); ++i)
			{
				const FCombatComboTransition& Tr = Row->Transitions[i];
				if (!Tr.TargetComboTag.IsValid())
				{
					OutErrors.Add(FString::Printf(TEXT("Node '%s' Transition[%d]: TargetComboTag is invalid."),
						*Row->ComboTag.ToString(), i));
				}
				else if (!DefinedNodes.Contains(Tr.TargetComboTag))
				{
					OutErrors.Add(FString::Printf(TEXT("Node '%s' Transition[%d]: TargetComboTag '%s' does not exist in NodesTable."),
						*Row->ComboTag.ToString(), i, *Tr.TargetComboTag.ToString()));
				}
				if (!Tr.TriggerInputIntentTag.IsValid() && !Tr.TriggerEventTag.IsValid())
				{
					OutErrors.Add(FString::Printf(TEXT("Node '%s' Transition[%d]: Both TriggerInputIntentTag and TriggerEventTag are empty."),
						*Row->ComboTag.ToString(), i));
				}
			}
		}
	}

	for (int32 i = 0; i < GlobalAbilities.Num(); ++i)
	{
		const FCombatGlobalAbilityEntry& Entry = GlobalAbilities[i];
		if (!Entry.AbilityTag.IsValid())
		{
			OutErrors.Add(FString::Printf(TEXT("GlobalAbilities[%d]: AbilityTag is invalid."), i));
		}
		else if (AbilityRegistry && !AbilityRegistry->FindDefinition(Entry.AbilityTag))
		{
			OutErrors.Add(FString::Printf(TEXT("GlobalAbilities[%d]: AbilityTag '%s' not found in AbilityRegistry."),
				i, *Entry.AbilityTag.ToString()));
		}
	}

	return OutErrors.Num() == InitialCount;
}
