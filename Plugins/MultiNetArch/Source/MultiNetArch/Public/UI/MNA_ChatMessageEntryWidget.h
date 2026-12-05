// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Types/MNA_ChatTypes.h"
#include "MNA_ChatMessageEntryWidget.generated.h"

class UTextBlock;

/**
 * Single chat row widget inside UMNA_ChatWidget.
 * Uses strict BindWidget for SenderTextBlock and ContentTextBlock.
 */
UCLASS(Abstract)
class MULTINETARCH_API UMNA_ChatMessageEntryWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Populate the row widget with the replicated chat message data */
	UFUNCTION(BlueprintCallable, Category = "MNA|Chat|UI")
	void SetupMessage(const FMNA_ChatMessageItem& InMessage);

	/** Read currently displayed sender prefix text (empty if not yet constructed) */
	UFUNCTION(BlueprintPure, Category = "MNA|Chat|UI")
	FString GetDisplayedSenderText() const;

	/** Read currently displayed message body text (empty if not yet constructed) */
	UFUNCTION(BlueprintPure, Category = "MNA|Chat|UI")
	FString GetDisplayedContentText() const;

protected:
	virtual void NativeConstruct() override;

	/** Apply CachedMessage onto bound TextBlocks once constructed */
	void ApplyCachedMessageToWidgets();

	/** Sender prefix and channel label: e.g. "[世界][Chef_1A2B]: " */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Chat|UI", meta = (BindWidget))
	TObjectPtr<UTextBlock> SenderTextBlock;

	/** Message text body */
	UPROPERTY(BlueprintReadOnly, Category = "MNA|Chat|UI", meta = (BindWidget))
	TObjectPtr<UTextBlock> ContentTextBlock;

	/** Cached message so SetupMessage works reliably before or after RebuildWidget/NativeConstruct */
	FMNA_ChatMessageItem CachedMessage;
	bool bHasCachedMessage = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MNA|Chat|Style")
	FLinearColor PlayerSenderColor = FLinearColor(0.42f, 0.85f, 1.0f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MNA|Chat|Style")
	FLinearColor PartySenderColor = FLinearColor(0.45f, 0.98f, 0.62f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MNA|Chat|Style")
	FLinearColor WhisperSenderColor = FLinearColor(0.96f, 0.58f, 1.0f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MNA|Chat|Style")
	FLinearColor SystemSenderColor = FLinearColor(1.0f, 0.88f, 0.32f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MNA|Chat|Style")
	FLinearColor AnnouncementSenderColor = FLinearColor(1.0f, 0.45f, 0.38f, 1.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MNA|Chat|Style")
	FLinearColor MessageBodyColor = FLinearColor(0.98f, 0.99f, 1.0f, 1.0f);
};

/**
 * Concrete out-of-the-box C++ chat message row widget constructed via UWidgetTree (zero Blueprint dependency).
 */
UCLASS()
class MULTINETARCH_API UMNA_DefaultChatMessageEntryWidget : public UMNA_ChatMessageEntryWidget
{
	GENERATED_BODY()

protected:
	virtual void InitializeNativeClassData() override;
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void EnsureEntryWidgetTreeBuilt();
};
