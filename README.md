# FloatingModMenu / LibTool

## Usage

To load the native library in your target application or game, use the code snippet below.

### Smali

```smali
const-string v0, "Bayo"
invoke-static {v0}, Ljava/lang/System;->loadLibrary(Ljava/lang/String;)V
```

### Java

```java
System.loadLibrary("Bayo");
```

### Kotlin

```kotlin
System.loadLibrary("Bayo")
```

