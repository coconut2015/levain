#!/bin/sh
# 'levain query catches': each 'catch' that hides an error or an exception.
# usage: catches.sh <levain>
set -e
levain=$1
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/bank/src" "$work/bank/test"
cd "$work/bank"

fail ()
{
    echo "$1"
    cat "$work/output"
    exit 1
}

# asks something, and compares the whole answer with the input
expect ()
{
    "$levain" query "$@" --no-proof > "$work/output" 2>&1 || fail "'$*' should have an answer"
    diff - "$work/output" > "$work/different" || fail "'$*' is different: $(cat "$work/different")"
}

cat > module.toml <<'E2'
name = "bank"
version = "1.0.0"
test = ["test"]
E2
cat > src/BankException.lev <<'E2'
import system:Exception

public class BankException : Exception
{
}
E2
cat > src/FrozenException.lev <<'E2'
import bank:BankException

public class FrozenException : BankException
{
}
E2
cat > src/PoorException.lev <<'E2'
import bank:BankException

public class PoorException : BankException
{
}
E2
cat > src/Account.lev <<'E2'
import bank:FrozenException
import bank:PoorException

class Account
{
    static void take (const int64 amount)
    {
        if (amount > 10)
        {
            throw PoorException ("poor")
        }
        if (amount == 3)
        {
            throw FrozenException ("frozen")
        }
    }
}
E2
cat > src/Main.lev <<'E2'
import bank:Account

class Main
{
    static void main ()
    {
        try Account.take (1)
    }
}
E2

expect catches <<'E2'
no 'catch' hides anything
E2

cat > src/Main.lev <<'E2'
import bank:Account
import bank:BankException
import bank:FrozenException
import bank:PoorException
import system:Error
import system:Exception
import system:IndexError

class Main
{
    static void wide (const int64 amount)
    {
        try
        {
            try Account.take (amount)
            if (amount == 5)
            {
                throw PoorException ("five")
            }
        }
        catch (const BankException exception)
        {
            print (exception.message)
        }
    }

    static void rest (const int64 amount)
    {
        try
        {
            try Account.take (amount)
        }
        catch (const FrozenException)
        {
            print ("frozen")
        }
        catch (const Exception)
        {
        }
    }

    static void exact (const int64 amount)
    {
        try
        {
            try Account.take (amount)
        }
        catch (const FrozenException)
        {
        }
        catch (const PoorException)
        {
        }
    }

    static void again (const int64 amount)
    {
        try
        {
            try Account.take (amount)
        }
        catch (const BankException exception)
        {
            print ("closing")
            throw exception
        }
    }

    static void sometimes (const int64 amount)
    {
        try
        {
            try Account.take (amount)
        }
        catch (const BankException exception)
        {
            if (amount == 3)
            {
                return
            }
            throw exception
        }
    }

    static void onBothSides (const int64 amount)
    {
        try
        {
            try Account.take (amount)
        }
        catch (const BankException exception)
        {
            if (amount == 3)
            {
                print ("three")
                throw exception
            }
            else
            {
                throw exception
            }
        }
    }

    static void afterLoop (const int64 amount)
    {
        try
        {
            try Account.take (amount)
        }
        catch (const BankException exception)
        {
            for (int64 i = 0; i < amount; ++i)
            {
                if (i == 1)
                {
                    continue
                }
                if (i == 2)
                {
                    break
                }
            }
            throw exception
        }
    }

    static void afterCleaning (const int64 amount)
    {
        try
        {
            try Account.take (amount)
        }
        catch (const BankException exception)
        {
            try
            {
                try Account.take (amount)
            }
            catch (const Exception other)
            {
                print (other.message)
            }
            throw exception
        }
    }

    static void afterFailure (const int64 amount)
    {
        try
        {
            try Account.take (amount)
        }
        catch (const BankException exception)
        {
            try
            {
                try Account.take (amount)
            }
            catch (const FrozenException other)
            {
                throw other
            }
            catch (const PoorException)
            {
            }
            throw exception
        }
    }

    static void afterCall (const int64 amount)
    {
        try
        {
            try Account.take (amount)
        }
        catch (const BankException exception)
        {
            try Account.take (amount)
            throw exception
        }
    }

    static void another (const int64 amount)
    {
        try
        {
            try Account.take (amount)
        }
        catch (const BankException exception)
        {
            print (exception.message)
            throw PoorException ("another one")
        }
    }

    static void taken (const int64 amount)
    {
        try
        {
            try Account.take (amount)
        }
        catch (const BankException exception)
        {
            try
            {
                throw exception
            }
            catch (const FrozenException)
            {
            }
            throw exception
        }
    }

    static void inSwitch (const int64 amount)
    {
        try
        {
            try Account.take (amount)
        }
        catch (const BankException exception)
        {
            switch (amount)
            {
                case 1:
                    throw exception
                default:
                    throw exception
            }
        }
    }

    static void outOfSwitch (const int64 amount)
    {
        try
        {
            try Account.take (amount)
        }
        catch (const BankException exception)
        {
            switch (amount)
            {
                case 1:
                    break
                default:
                    throw exception
            }
        }
    }

    static void withFinally (const int64 amount)
    {
        try
        {
            try Account.take (amount)
        }
        catch (const BankException exception)
        {
            try
            {
                throw exception
            }
            finally
            {
                print ("cleaned up")
            }
        }
    }

    static void errors (const int64[] values)
    {
        try
        {
            print (values[3])
        }
        catch (const IndexError)
        {
        }
        catch (const Error error)
        {
            error.printTrace ()
        }
        try
        {
            print (values[4])
        }
        catch (const Error)
        {
            print ("failed")
        }
    }

    static void main ()
    {
        Main.wide (5)
        Main.rest (3)
        Main.exact (3)
        try Main.again (2)
        try Main.sometimes (2)
        try Main.onBothSides (2)
        try Main.afterLoop (2)
        try Main.afterCleaning (2)
        try Main.afterFailure (2)
        try Main.afterCall (2)
        try Main.another (2)
        try Main.taken (2)
        try Main.inSwitch (2)
        try Main.outOfSwitch (2)
        try Main.withFinally (2)
        Main.errors ([1])
    }
}
E2
cat > test/MainTest.lev <<'E2'
import bank:Main
import system:Error

class MainTest
{
    @test
    static void quiet ()
    {
        try
        {
            Main.exact (1)
        }
        catch (const Error)
        {
        }
    }
}
E2

# not where each exception has its name, or is always thrown again
expect catches <<'E2'
src/Main.lev:21: bank:Main.wide catches bank:BankException, and so
    bank:FrozenException, which comes from 'bank:Account.take'
    bank:PoorException, which comes from 'bank:Account.take'
src/Main.lev:37: bank:Main.rest catches system:Exception, and so
    bank:PoorException, which comes from 'bank:Account.take'
src/Main.lev:75: bank:Main.sometimes catches bank:BankException, and so
    bank:FrozenException, which comes from 'bank:Account.take'
    bank:PoorException, which comes from 'bank:Account.take'
src/Main.lev:140: bank:Main.afterCleaning catches system:Exception, and so
    bank:FrozenException, which comes from 'bank:Account.take'
    bank:PoorException, which comes from 'bank:Account.take'
src/Main.lev:154: bank:Main.afterFailure catches bank:BankException, and so
    bank:FrozenException, which comes from 'bank:Account.take'
    bank:PoorException, which comes from 'bank:Account.take'
src/Main.lev:177: bank:Main.afterCall catches bank:BankException, and so
    bank:FrozenException, which comes from 'bank:Account.take'
    bank:PoorException, which comes from 'bank:Account.take'
src/Main.lev:190: bank:Main.another catches bank:BankException, and so
    bank:FrozenException, which comes from 'bank:Account.take'
    bank:PoorException, which comes from 'bank:Account.take'
src/Main.lev:203: bank:Main.taken catches bank:BankException, and so
    bank:FrozenException, which comes from 'bank:Account.take'
    bank:PoorException, which comes from 'bank:Account.take'
src/Main.lev:240: bank:Main.outOfSwitch catches bank:BankException, and so
    bank:FrozenException, which comes from 'bank:Account.take'
    bank:PoorException, which comes from 'bank:Account.take'
src/Main.lev:277: bank:Main.errors catches system:IndexError and does not use it
src/Main.lev:288: bank:Main.errors catches system:Error and does not use it
test/MainTest.lev:13: bank:MainTest.quiet catches system:Error and does not use it
E2
"$levain" query catches --json --no-proof > "$work/output" 2>&1 || fail "it should have an answer"
for line in \
    '"function": "bank:Main.wide", "catches": "bank:BankException", "isSilent": false, "exception": "bank:PoorException", "way": "'"'bank:Account.take'"'", "isTest": false' \
    '"catches": "system:Error", "isSilent": true, "exception": null, "way": null, "isTest": false' \
    '"function": "bank:MainTest.quiet", "catches": "system:Error", "isSilent": true, "exception": null, "way": null, "isTest": true'
do
    grep -qF "$line" "$work/output" || fail "this should be there: $line"
done
