# Collections and events

[Library API index](../Library-API.md) · [Usage guide](../Standard-Library.md)

## System.Collections.Generic

### BinaryTree

`public sealed class BinaryTree<T> : IStringable` · [Declaration](../../stdlib/System/Collections/Generic/BinaryTree.bolt)

Build an arbitrary shape with the node indexes returned by the add methods. An empty root or missing relative has index `-1`. Each node index belongs to its tree and stays valid until that node is removed or the tree is cleared. Removed indexes can be reused. `RemoveSubtree` includes the given node and every descendant. Iteration and `ToArray()` visit nodes in order (left subtree, node, right subtree). Printing starts at the root and displays one node per line, with two spaces per level and `L:` or `R:` on each child. An empty tree prints as `[]`.

```text
int Count { get; }
int Length { get; }
int Root { get; }
int AddRoot(T value)
int AddLeft(int parent, T value)
int AddRight(int parent, T value)
int LeftOf(int node)
int RightOf(int node)
int ParentOf(int node)
T this[int node] { get; set; }
void RemoveSubtree(int node)
void Clear()
T[] ToArray()
SnapshotEnumerator<T> GetEnumerator()
string ToString() : IStringable<T>
```

### BufferEnumerator

`public struct BufferEnumerator<T>` · [Declaration](../../stdlib/System/Collections/Generic/List.bolt#L104)

```text
BufferEnumerator(Bolt.Runtime.Buffer<T>* values, ulong* revision)
bool MoveNext()
T& Current { get; }
```

### CollectionFormatting

`public static class CollectionFormatting` · [Declaration](../../stdlib/System/Collections/Generic/Formatting.bolt#L3)

```text
string JoinValues<T>(T[] values) : IStringable<T>
string Braces(string[]& pieces)
```

### Deque

`public sealed class Deque<T> : IStringable` · [Declaration](../../stdlib/System/Collections/Generic/Deque.bolt)

Both ends support amortized constant-time insertion and constant-time removal. Iteration starts at the front. The try methods return `false` on an empty deque. Printing lists the values from front to back in square brackets.

```text
int Count { get; }
int Length { get; }
void AddFirst(T value)
void AddLast(T value)
T PeekFirst()
T PeekLast()
T RemoveFirst()
T RemoveLast()
bool TryRemoveFirst(T& value)
bool TryRemoveLast(T& value)
void Clear()
T[] ToArray()
SnapshotEnumerator<T> GetEnumerator()
string ToString() : IStringable<T>
```

### Dictionary

`public sealed class Dictionary<TKey, TValue> : IStringable` · [Declaration](../../stdlib/System/Collections/Generic/Dictionary.bolt#L6)

```text
Dictionary(int capacity = 0)
int Length { get; }
int Count { get; }
int Capacity { get; }
TValue this[TKey key] { get; set; }
TValue& GetRef(const TKey& key)
void Add(TKey key, TValue value)
void Set(TKey key, TValue value)
bool ContainsKey(const TKey& key)
bool TryGetValue(const TKey& key, TValue& value)
bool Remove(const TKey& key)
void Clear()
void Reserve(int capacity)
KeyValuePair<TKey, TValue> EntryAt(int index)
TKey[] Keys { get; }
TValue[] Values { get; }
HashEnumerator<TKey, TValue> GetEnumerator()
static bool operator ==(const Dictionary<TKey, TValue>& a, const Dictionary<TKey, TValue>& b)
ulong GetHashCode()
string ToString() : IStringable<TKey>, IStringable<TValue>
```

### HashEntry

`public struct HashEntry<TKey, TValue>` · [Declaration](../../stdlib/System/Collections/Generic/HashTable.bolt#L5)

```text
TKey Key
TValue Value
ulong Hash
int Next
HashEntry(TKey key, TValue value, ulong hash, int next)
```

### HashEnumerator

`public struct HashEnumerator<TKey, TValue>` · [Declaration](../../stdlib/System/Collections/Generic/HashTable.bolt#L182)

```text
HashEnumerator()
HashEnumerator(Bolt.Runtime.Buffer<HashEntry<TKey, TValue>>* entries, ulong* version)
bool MoveNext()
TKey Key { get; }
KeyValuePair<TKey, TValue> Current { get; }
```

### HashSet

`public sealed class HashSet<T> : IStringable` · [Declaration](../../stdlib/System/Collections/Generic/HashSet.bolt#L6)

```text
HashSet(int capacity = 0)
int Length { get; }
int Count { get; }
int Capacity { get; }
bool Add(T value)
bool Remove(const T& value)
bool Contains(const T& value)
void Clear()
void Reserve(int capacity)
T ItemAt(int index)
T[] ToArray()
HashSetEnumerator<T> GetEnumerator()
static bool operator ==(const HashSet<T>& a, const HashSet<T>& b)
ulong GetHashCode()
string ToString() : IStringable<T>
```

### HashSetEnumerator

`public struct HashSetEnumerator<T>` · [Declaration](../../stdlib/System/Collections/Generic/HashSet.bolt#L38)

```text
HashSetEnumerator(HashEnumerator<T, bool> iterator)
bool MoveNext()
T Current { get; }
```

### HashTable

`public sealed class HashTable<TKey, TValue>` · [Declaration](../../stdlib/System/Collections/Generic/HashTable.bolt#L16)

```text
HashTable(int capacity = 0)
int Length { get; }
int Capacity { get; }
int Find(const TKey& key)
bool ContainsKey(const TKey& key)
bool Put(TKey key, TValue value, bool overwrite)
TValue& Get(const TKey& key)
bool TryGetValue(const TKey& key, TValue& value)
bool Remove(const TKey& key)
void Clear()
void Reserve(int capacity)
TKey KeyAt(int index)
TValue ValueAt(int index)
KeyValuePair<TKey, TValue> EntryAt(int index)
bool SameEntries(const HashTable<TKey, TValue>& other, bool compareValues)
ulong ContentHash(bool includeValues)
HashEnumerator<TKey, TValue> GetEnumerator()
```

### KeyValuePair

`public struct KeyValuePair<TKey, TValue>` · [Declaration](../../stdlib/System/KeyValuePair.bolt#L2)

```text
TKey Key { get; }
TValue Value { get; }
KeyValuePair(TKey key, TValue value)
```

### LinkedList

`public sealed class LinkedList<T> : IStringable` · [Declaration](../../stdlib/System/Collections/Generic/LinkedList.bolt)

A doubly linked list with amortized constant-time insertion and constant-time removal at the ends. `AddBefore`, `AddAfter`, and `Remove` search from the front for the first matching value and return `false` if it is absent. Iteration starts at the front. Printing lists the values from first to last in square brackets.

```text
int Count { get; }
int Length { get; }
T First { get; }
T Last { get; }
void AddFirst(T value)
void AddLast(T value)
bool AddBefore(const T& existing, T value)
bool AddAfter(const T& existing, T value)
bool Contains(const T& value)
bool Remove(const T& value)
T RemoveFirst()
T RemoveLast()
void Clear()
T[] ToArray()
SnapshotEnumerator<T> GetEnumerator()
string ToString() : IStringable<T>
```

### List

`public sealed class List<T> : IStringable` · [Declaration](../../stdlib/System/Collections/Generic/List.bolt#L7)

```text
List(int capacity = 0)
int Length { get; }
int Count { get; }
int Capacity { get; }
T ItemAt(int index)
T& this[int index] { get; }
void Reserve(int capacity)
void Add(T value)
void AddRange(const T[]& values)
void AddRange(const T[]& values, int offset, int count)
void AddRange(const List<T>& values)
void Insert(int index, T value)
void RemoveAt(int index)
int IndexOf(const T& value)
bool Contains(const T& value)
bool Remove(const T& value)
void Clear()
T[] ToArray()
BufferEnumerator<T> GetEnumerator()
static bool operator ==(const List<T>& a, const List<T>& b)
ulong GetHashCode()
string ToString() : IStringable<T>
```

### PriorityQueue

`public sealed class PriorityQueue<TElement, TPriority> : IStringable` · [Declaration](../../stdlib/System/Collections/Generic/PriorityQueue.bolt)

The smallest priority leaves first. Enqueue and dequeue take logarithmic time, and peek takes constant time. Ordering uses `<` on the priority type and requires a strict weak ordering. Ties can leave in any order. The try methods return both the element and its priority on success and leave the outputs alone on an empty queue. Printing shows `[priority: element, ...]` in dequeue order and preserves the queue.

```text
PriorityQueue(int capacity = 0)
int Count { get; }
int Length { get; }
void Enqueue(TElement element, TPriority priority)
TElement Peek()
TElement Dequeue()
bool TryPeek(TElement& element, TPriority& priority)
bool TryDequeue(TElement& element, TPriority& priority)
void Clear()
string ToString() : IStringable<TElement>, IStringable<TPriority>
```

### Queue

`public sealed class Queue<T> : IStringable` · [Declaration](../../stdlib/System/Collections/Generic/Queue.bolt#L9)

```text
Queue(int capacity = 0)
int Length { get; }
int Count { get; }
int Capacity { get; }
void Reserve(int capacity)
void Enqueue(T value)
T Dequeue()
T Peek()
bool TryDequeue(T& value)
void Clear()
T ItemAt(int index)
bool Contains(const T& value)
T[] ToArray()
QueueEnumerator<T> GetEnumerator()
static bool operator ==(const Queue<T>& a, const Queue<T>& b)
ulong GetHashCode()
string ToString() : IStringable<T>
```

### QueueEnumerator

`public struct QueueEnumerator<T>` · [Declaration](../../stdlib/System/Collections/Generic/Queue.bolt#L146)

```text
QueueEnumerator(Bolt.Runtime.Buffer<T>* a, Bolt.Runtime.Buffer<T>* b, ulong* r, int firstIndex = -1)
bool MoveNext()
T Current { get; }
```

### SnapshotEnumerator

`public struct SnapshotEnumerator<T>` · [Declaration](../../stdlib/System/Collections/Generic/SnapshotEnumerator.bolt)

This iterator owns a snapshot. Later edits to the source collection do not affect its traversal. Creating the snapshot takes time and space proportional to the element count.

```text
SnapshotEnumerator(T[] values)
bool MoveNext()
T Current { get; }
```

### SortedDictionary

`public sealed class SortedDictionary<TKey, TValue> : IStringable` · [Declaration](../../stdlib/System/Collections/Generic/SortedDictionary.bolt)

Entries use ascending key order for iteration, indexing by position with `EntryAt`, and the `Keys` and `Values` snapshots. Lookup uses binary search. Insertion and removal can shift a linear number of entries. Keys must have a strict weak ordering under `<`. Keys are equivalent when neither compares less than the other. `Add` rejects equivalent keys, `TryAdd` returns `false`, and `Set` or the indexer updates the stored value. Printing shows `{key: value, ...}` in key order.

```text
int Count { get; }
int Length { get; }
bool TryAdd(TKey key, TValue value)
void Add(TKey key, TValue value)
void Set(TKey key, TValue value)
TValue this[TKey key] { get; set; }
bool ContainsKey(const TKey& key)
bool TryGetValue(const TKey& key, TValue& value)
bool Remove(const TKey& key)
void Clear()
KeyValuePair<TKey, TValue> EntryAt(int index)
TKey[] Keys { get; }
TValue[] Values { get; }
SnapshotEnumerator<KeyValuePair<TKey, TValue>> GetEnumerator()
string ToString() : IStringable<TKey>, IStringable<TValue>
```

### SortedSet

`public sealed class SortedSet<T> : IStringable` · [Declaration](../../stdlib/System/Collections/Generic/SortedSet.bolt)

Shares the ordering and complexity of `SortedDictionary`. `Add` returns `false` for an equivalent value. `ItemAt(0)` returns the smallest value. Printing uses braces and preserves the element ordering.

```text
int Count { get; }
int Length { get; }
bool Add(T value)
bool Contains(const T& value)
bool Remove(const T& value)
void Clear()
T ItemAt(int index)
T[] ToArray()
SnapshotEnumerator<T> GetEnumerator()
string ToString() : IStringable<T>
```

### Stack

`public sealed class Stack<T> : IStringable` · [Declaration](../../stdlib/System/Collections/Generic/Stack.bolt)

Last in, first out. `Pop` and `Peek` require a nonempty stack. Their try forms return `false` on an empty stack. Iteration and `ToArray()` start at the top. Printing lists the values from top to bottom in square brackets.

```text
Stack(int capacity = 0)
int Count { get; }
int Length { get; }
void Push(T value)
T Peek()
T Pop()
bool TryPeek(T& value)
bool TryPop(T& value)
void Clear()
T[] ToArray()
SnapshotEnumerator<T> GetEnumerator()
string ToString() : IStringable<T>
```

## System.Events

### EventStorage

`public sealed class EventStorage<T...>` · [Declaration](../../stdlib/System/Events.bolt#L6)

```text
EventStorage()
void Subscribe(System.Action<T...> handler)
void Unsubscribe(System.Action<T...> handler)
void Raise(T... values)
```
