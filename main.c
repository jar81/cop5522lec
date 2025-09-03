#include "parser.c"
#include <unistd.h>
#include <time.h>
#include <sys/wait.h>
#include <errno.h>
#include <fcntl.h>

typedef struct {
    char** args;
} command;

typedef struct {
    int pid;
    int cmds;
    char cmd[256];
} process;

void get_env(char* string, char* copyOfEnv);
char* search_path(char* value, tokenlist* paths);

void get_commands(tokenlist* tokens, tokenlist* paths, command* commands, int* size);
void pipe_2(command* commands, tokenlist* paths, int* cmds, int isBg, char* input, process* array);
void pipe_3(command* commands, tokenlist* paths, int* cmds, int isBg, char* input, process* array);
int pipingCheck(tokenlist *tokens);

int addBgProcess(int pid, char* cmd, process* array, int cmds);
int removeBgProcess(int index, process* array);

int redirectionCheck(tokenlist* tokens);
void redirect(tokenlist* tokens, char* path, int* cmds, char* input, process* bgProcesses);

int main()
{
    int notDone = 1;
    int cmds = 0;

    time_t begin, end;
    time(&begin);

    char copyOfPath[256] = "";
    char* possiblePaths = getenv("PATH");
    tokenlist* paths = get_tokens(possiblePaths, ":");

    char *tilde = getenv("HOME");

    process bgProcesses[10];

    for (int i = 0; i < 10; i++)
    {
        bgProcesses[i].pid = -1;
        bgProcesses[i].cmds = 0;
        memset(bgProcesses[i].cmd, 0, sizeof bgProcesses[i].cmd);
    }

    while (notDone)
    {
        for (int i = 0; i < 10; i++)
        {
            if (bgProcesses[i].pid != -1)
            {
                int waitStatus = waitpid(bgProcesses[i].pid, NULL, WNOHANG);
                if (waitStatus != 0)
                {
                    printf("[%i]+ %s\n", i + 1, bgProcesses[i].cmd);
                    cmds += bgProcesses[i].cmds;
                    removeBgProcess(i, bgProcesses);
                }
            }
        }
        usleep(100000);

        // Main prompt for shell
        printf("%s", getenv("USER"));
        printf("@%s : ", getenv("MACHINE"));
        printf("%s > ", getenv("PWD"));

        fflush(stdin);
        char *input = get_input();

        tokenlist *tokens = get_tokens(input, " ");
        int isBg = 0;

        // Does one pass through tokens and changes valid environment variables
        for (int i = 0; i < tokens->size; i++)
        {
            // Checks if first character in the string is a $
            if (tokens->items[i][0] == '$')
            {
                char result[256] = "";
                get_env(tokens->items[i], result);

                // Checks to see if result and token are different
                if (strcmp(tokens->items[i], result) != 0)
                {
                    // Clears memory at token location and reallocates space
                    free(tokens->items[i]);
                    tokens->items[i] = (char *) malloc(strlen(result) + 1);
                    strcpy(tokens->items[i], result);
                }
            }
            if(strncmp(tokens->items[i],"~",1) == 0 &&
               (strlen(tokens->items[i]) == 1 ||tokens->items[i][1] == '/'))
            {   //TILDE EXPANSION
                int expansion = strlen(tilde) + strlen(tokens->items[i]) - 1;
                char* temp = (char*) calloc(expansion, sizeof(char));
                for(int j = 0;j < expansion;++j)
                    temp[j] = '-';
                for(int j = 0;j < strlen(tilde);++j)
                    temp[j] = tilde[j];
                for(int j = 1;j < strlen(tokens->items[i]);++j)
                    temp[strlen(tilde)+j-1] = tokens->items[i][j];
                temp[expansion] = '\0';
                free(tokens->items[i]);
                tokens->items[i] = (char*) calloc(expansion, sizeof(char));
                strcpy(tokens->items[i],temp);
            }
        }

        if (strcmp(tokens->items[tokens->size - 1], "&") == 0)
            isBg = 1;

        int commandsSize = 0;
        command commands[10];
        get_commands(tokens, paths, commands, &commandsSize);

        int redirection = redirectionCheck(tokens);
        int piping = pipingCheck(tokens);

        char* path;
        path = search_path(commands[0].args[0], paths);

        if(piping == 0 && redirection == 0) // No piping and no redirection detected
        {
            if (strcmp(commands[0].args[0], "exit") == 0) // Built-in exit command
            {
                notDone = 0;

                while (bgProcesses[0].pid != -1)
                {
                    for (int i = 0; bgProcesses[i].pid != -1; i++)
                    {
                        int waitStatus = waitpid(bgProcesses[i].pid, NULL, WNOHANG);
                        if (waitStatus != 0)
                        {
                            printf("[%i]+ %s\n", i + 1, bgProcesses[i].cmd);
                            cmds += bgProcesses[i].cmds;
                            removeBgProcess(i, bgProcesses);
                        }
                    }
                }

                time(&end);
                time_t time_elapsed = end - begin;

                printf("Shell ran for %ld seconds ", time_elapsed);
                printf("and executed %i commands.\n", cmds);
            }
            else if (strcmp(commands[0].args[0], "cd") == 0) // Built-in cd command
            {   // Changes current working directory //No arguments, change to $HOME
                if(tokens->size == 1)
                {
                    chdir(getenv("HOME"));
                    char *cwd = getcwd(NULL,0);
                    setenv("PWD", cwd, 1);
                    free(cwd);
                    cmds++;
                }
                else
                {
                    if(tokens->size > 2) // Signal error if more than one argument present
                        printf("cd: too many arguments\n");
                    else
                    {
                        if(chdir(tokens->items[1]) == 0)
                        {
                            char *cwd = getcwd(NULL,0);
                            setenv("PWD", cwd, 1);
                            free(cwd);
                            cmds++;
                        }
                        else    // Signal error if target does not exist & not a directory
                            printf("cd: %s: %s\n", tokens->items[1], strerror(errno));
                    }
                }
            }
            else if (strcmp(commands[0].args[0], "echo") == 0) // Built-in echo command
            {
                for (int j = 1; commands[0].args[j] != NULL; j++)
                    printf("%s ",commands[0].args[j]);

                printf("\n");
                cmds++;
            }
            else if (strcmp(commands[0].args[0], "jobs") == 0) // Built-in jobs command
            {
                for(int i = 0; i < 10; i++)
                    if(bgProcesses[i].pid != -1)
                        printf("[%d]: %d %s\n ",i+1, bgProcesses[i].pid, bgProcesses[i].cmd);

                printf("\n");
                cmds++;
                // Output list of active background process
            }
            else if (path != NULL) // External Commands
            {
                int pid = fork();
                if (pid == 0) // TOO MANY PIPES/REDIRECTS = CRASH - MOVE TO END???
                {
                    execv(path, commands[0].args);
                    // This line is only reached if there was an error with execv
                    exit(errno);
                }
                else
                {
                    int status;

                    // Parent process only waits when it isn't a background process
                    if (!isBg)
                        waitpid(pid, &status, 0);
                    else
                    {
                        int jobNum = addBgProcess(pid, input, bgProcesses, 1);
                        printf("[%i] %i\n", jobNum + 1, pid);
                    }

                    if (WIFEXITED(status) && !isBg)
                    {
                        if (WEXITSTATUS(status) == 0)
                        {
                            cmds++;
                        }
                    }
                }
            }
        }
        else if(redirection > 0 && piping > 0) //Redirection and piping found in same line
        {
            printf("Piping with redirection (or vice versa) not supported...\n");
        }
        else if(piping == 1) //1 pipe b/w two cmds
        {
            pipe_2(commands, paths, &cmds, isBg, input, bgProcesses);
        }
        else if(piping == 2) //2 pipes b/w 3 cmds
        {
            pipe_3(commands, paths, &cmds, isBg, input, bgProcesses);
        }
        else if(piping > 2) //More than 2 pipes, cmds = # of pipes + 1
        {
            printf("More than 3 commands is not supported...\n");
        }
        else if(redirection == 0)
        {
            printf("Invalid redirection sequence entered\n");
        }
        else if(redirection == 1) //Redirection ONLY
        {
            redirect(tokens, path, &cmds, input, bgProcesses);
        }

        free(path);
        free(input);
        free(commands->args);
        free_tokens(tokens);
    }

    free_tokens(paths);
    return 0;
}

void get_env(char* string, char* copyOfEnv)
{
    char stringWithout$[256] = "";
    // Removes $ from beginning of environment variable token
    memcpy(stringWithout$, &string[1], strlen(string));
    char* temp = getenv(stringWithout$);

    // Checks if the environment variable is even valid
    if (temp != NULL)
    {
        // Creates copy of environment variable for possible modifications
        strcpy(copyOfEnv, temp);
    }
    else
    {
        strcpy(copyOfEnv, string);
    }
}

char* search_path(char* value, tokenlist* paths)
{
    // Loops through possible paths in tokenlist
    for (int i = 0; i < paths->size; i++)
    {
        // Concatenates token to end of possible paths
        char* path = (char*) malloc(sizeof(char) * 256);
        strcat(path, paths->items[i]);
        strcat(path, "/");
        strcat(path, value);

        // Checks if a file exists and that it is executable
        if (access(path, X_OK) == 0)
        {
            return path;
        }
    }
    return NULL;
}

void get_commands(tokenlist* tokens, tokenlist* paths, command* commands, int* size)
{
    int index = 0;
    for (int i = 0; i < tokens->size; i++)
    {
        // Checks for external functions, ignoring built-ins
        if ((search_path(tokens->items[i], paths) != NULL) ||
            strcmp(tokens->items[i], "exit") == 0 ||
            strcmp(tokens->items[i], "cd") == 0 ||
            strcmp(tokens->items[i], "jobs") == 0)
        {
            (*size)++;
            int index2 = 0;
            commands[index].args = (char **) malloc(sizeof(char *) * 10);
            commands[index + 1].args = NULL;
            commands[index].args[index2++] = tokens->items[i];
            // Loops through tokens after command to find arguments
            for (int j = i + 1; j < tokens->size; j++)
            {
                if ((search_path(tokens->items[j], paths) == NULL &&
                     strcmp(tokens->items[j], "|") != 0 &&
                     strcmp(tokens->items[j], "<") != 0 &&
                     strcmp(tokens->items[j], ">") != 0 &&
                     strcmp(tokens->items[j], "&") != 0) ||
                    strcmp (tokens->items[i], "echo") == 0)
                {
                    commands[index].args[index2] = tokens->items[j];
                    index2++;
                }
                else
                {
                    i = j - 1;
                    break;
                }
            }
            commands[index].args[index2] = NULL;
            index++;

            if (strcmp(tokens->items[i], "echo") == 0)
                break;
        }
    }
}

void pipe_2(command* commands, tokenlist* paths, int* cmds, int isBg, char* input, process* array)
{
    int status1, status2;
    int p_fds[2];
    pipe(p_fds);

    // Executes first command in pipe
    int pid1 = fork();
    if (pid1 == 0)
    {
        close(1);
        dup(4);
        close(3);
        close(4);
        execv(search_path(commands[0].args[0], paths), &commands[0].args[0]);
        exit(errno);
    }

    // Executes second command in pipe
    int pid2 = fork();
    if (pid2 == 0)
    {
        close(0);
        dup(3);
        close(3);
        close(4);
        execv(search_path(commands[1].args[0], paths), &commands[1].args[0]);
        exit(errno);
    }

    // Final cleanup for parent process
    close(3);
    close(4);

    // Only waits when command isn't in background
    if (!isBg)
    {
        waitpid(pid1, &status1, 0);
        waitpid(pid2, &status2, 0);
    }
    // Adds final command in chain to background process array
    else
    {
        int jobNum = addBgProcess(pid2, input, array, 2);
        printf("[%i] %i\n", jobNum + 1, pid2);
        return;
    }

    // Error checking to find out if any command failed
    if (WEXITSTATUS(status1) != 0)
    {
        printf("Command: (%s", commands[0].args[0]);
        for (int i = 1; i < 10; i++)
        {
            if (commands[0].args[i] != NULL)
                printf(" %s", commands[0].args[i]);
            else
                break;
        }
        printf(") did not work\n");
        return;
    }
    else if (WEXITSTATUS(status2) != 0)
    {
        printf("Command: (%s", commands[1].args[0]);
        for (int i = 1; i < 10; i++)
        {
            if (commands[0].args[i] != NULL)
                printf(" %s", commands[1].args[i]);
            else
                break;
        }
        printf(") did not work\n");
        return;
    }

    *(cmds) += 2;
}

void pipe_3(command* commands, tokenlist* paths, int* cmds, int isBg, char* input, process* array)
{
    int status1, status2, status3;
    int p1_to_p2[2];
    int p2_to_p3[2];
    pipe(p1_to_p2);
    pipe(p2_to_p3);

    // Executes first command in pipe
    int pid1 = fork();
    if (pid1 == 0)
    {
        close(1);
        dup(4);
        close(3);
        close(4);
        close(5);
        close(6);
        execv(search_path(commands[0].args[0], paths), &commands[0].args[0]);
        exit(errno);
    }

    // Executes second command in pipe
    int pid2 = fork();
    if (pid2 == 0)
    {
        close(0);
        close(1);
        dup2(3, 0);
        dup2(6, 1);
        close(3);
        close(4);
        close(5);
        close(6);
        execv(search_path(commands[1].args[0], paths), &commands[1].args[0]);
        exit(errno);
    }

    // Executes third command in pipe
    int pid3 = fork();
    if (pid3 == 0)
    {
        close(0);
        dup(5);
        close(3);
        close(4);
        close(5);
        close(6);
        execv(search_path(commands[2].args[0], paths), &commands[2].args[0]);
        exit(errno);
    }

    // Final cleanup for parent process
    close(3);
    close(4);
    close(5);
    close(6);

    // Only waits when command isn't in background
    if (!isBg)
    {
        waitpid(pid1, &status1, 0);
        waitpid(pid2, &status2, 0);
        waitpid(pid3, &status3, 0);
    }
    // Adds final command in chain to background process array
    else
    {
        int jobNum = addBgProcess(pid3, input, array, 3);
        printf("[%i] %i\n", jobNum + 1, pid3);
        return;
    }

    // Error checking to find out if any command failed
    if (WEXITSTATUS(status1) != 0)
    {
        printf("Command: (%s", commands[0].args[0]);
        for (int i = 1; i < 10; i++)
        {
            if (commands[0].args[i] != NULL)
                printf(" %s", commands[0].args[i]);
            else
                break;
        }
        printf(") did not work\n");
        return;
    }
    else if (WEXITSTATUS(status2) != 0)
    {
        printf("Command: (%s", commands[1].args[0]);
        for (int i = 1; i < 10; i++)
        {
            if (commands[0].args[i] != NULL)
                printf(" %s", commands[1].args[i]);
            else
                break;
        }
        printf(") did not work\n");
        return;
    }
    else if (WEXITSTATUS(status3) != 0)
    {
        printf("Command: (%s", commands[2].args[0]);
        for (int i = 1; i < 10; i++)
        {
            if (commands[0].args[i] != NULL)
                printf(" %s", commands[2].args[i]);
            else
                break;
        }
        printf(") did not work\n");
        return;
    }

    *(cmds) += 3;
}

// added mj 9/12
// Checks if command contains either type of redirection
int redirectionCheck(tokenlist* tokens)
{
    int countL = 0;
    int countG = 0;

    for(int i = 0; i < tokens->size;i++)
    {
        if(strcmp(tokens->items[i], ">") == 0)
            countG++;
        if(strcmp(tokens->items[i], "<") == 0)
            countL++;
    }
    if(countL > 1 || countG > 1 || (countL == 0 && countG == 0))
        return 0;
    else
        return 1;
}

// Checks if command contains pipes
int pipingCheck(tokenlist *tokens)
{
    int count = 0;
    for(int i = 0;i < tokens-> size;i++)
    {
        if(strcmp(tokens->items[i], "|") == 0)
            count++;
    }
    return count;
}

// Adds new process to back of array
int addBgProcess(int pid, char* cmd, process* array, int cmds)
{
    for (int i = 0; i < 10; i++)
    {
        if (array[i].pid == -1)
        {
            array[i].pid = pid;
            array[i].cmds = cmds;
            strcpy(array[i].cmd, cmd);
            return i;
        }
    }
    return -1;
}

// Removes process from array and shifts to left to fill gap
int removeBgProcess(int index, process* array)
{
    array[index].pid = -1;
    memset(array[index].cmd, 0, sizeof array[index].cmd);
    array[index].cmds = 0;

    int i = index + 1;
    while (array[i].pid != -1 && i <= 9)
    {
        array[i - 1].pid = array[i].pid;
        strcpy(array[i - 1].cmd, array[i].cmd);
        array[i - 1].cmds = array[i].cmds;
        i++;
    }
    array[i - 1].pid = -1;
    memset(array[i - 1].cmd, 0, sizeof array[i - 1].cmd);
    array[i - 1].cmds = 0;
}

// Handles three cases of redirection
void redirect(tokenlist* tokens, char* path, int* cmds, char* input, process* bgProcesses)
{
    int rd_in = -1, rd_out = -1;
    tokenlist* rd_tokens = new_tokenlist();
    for(int i = 0;i < tokens->size;i++)
    {
        if(strcmp(tokens->items[i],"<") == 0)
            rd_in = i+1;	//STORES INDEX FOR FILE THAT IS REDIRECTED TO INPUT
        else if(strcmp(tokens->items[i],">") == 0)
            rd_out = i+1;	//STORES INDEX FOR FILE THAT IS REDIRECTED TO OUTPUT
        else if(rd_in == -1 && rd_out == -1)
            add_token(rd_tokens,tokens->items[i]); //FOR EXECV FUNCTION
    }

    int isBg = 0;
    if (strcmp(tokens->items[tokens->size - 1], "&") == 0)
        isBg = 1;

    if (rd_in == -1 && rd_out > 0)
    {   //CMD > FILE //Writes standard output to FILE
        //Creates FILE if it does not exist //Overwrite FILE if it does exist
        int fd = open(tokens->items[rd_out],O_RDWR|O_CREAT|O_TRUNC,0666);
        pid_t pid = fork();
        if(pid == 0)
        {
            close(1); dup(fd); close(fd);
            if(path != NULL)
                execv(path, rd_tokens->items);
            exit(errno);
        }
        else
        {
            int status;
            close(fd);

            if(!isBg)
                waitpid(pid,&status,0);
            else
                printf("[%i] %i\n", addBgProcess(pid, input, bgProcesses, 1)+ 1, pid);

            if(WIFEXITED(status) && !isBg)
                if(WEXITSTATUS(status) == 0)
                    ++*(cmds);
        }
    }
    else if (rd_in > 0 && rd_out == -1)
    {   //CMD < FILE //Receives standard input from FILE
        //Signal error if FILE does not exist or is not a file
        int fd = open(tokens->items[rd_in],O_RDONLY,0666);
        if(fd < 0)
        {
            printf("%s: %s\n",tokens->items[rd_in],strerror(errno)); return;
        }

        pid_t pid = fork();
        if(pid == 0)
        {
            close(0); dup(fd); close(fd);
            if(path != NULL)
                execv(path, rd_tokens->items);
            exit(errno);
        }
        else
        {
            int status;
            close(fd);

            if(!isBg)
                waitpid(pid,&status,0);
            else
                printf("[%i] %i\n", addBgProcess(pid, input, bgProcesses, 1)+ 1, pid);

            if(WIFEXITED(status) && !isBg)
                if(WEXITSTATUS(status) == 0)
                    ++*(cmds);
        }
    }
    else if(rd_in > 0 && rd_out > 0)
    {   // CMD < FILE > FILE and CMD > FILE < FILE
        int fd1 = open(tokens->items[rd_in], O_RDONLY, 0666);
        if(fd1 < 0)
        {
            printf("%s: %s\n",tokens->items[rd_in],strerror(errno)); return;
        }

        int fd2 = open(tokens->items[rd_out], O_RDWR | O_CREAT |O_TRUNC,0666);
        pid_t pid = fork();
        if(pid == 0)
        {
            close(0); close(1);
            dup(fd1); dup(fd2);
            close(fd1); close(fd2);

            if(path != NULL)
                execv(path, rd_tokens->items);
            exit(errno);
        }
        else
        {
            int status;
            close(fd1); close(fd2);

            if(!isBg)
                waitpid(pid,&status,0);
            else
                printf("[%i] %i\n", addBgProcess(pid, input, bgProcesses, 1)+ 1, pid);

            if(WIFEXITED(status) && !isBg)
                if(WEXITSTATUS(status) == 0)
                    ++*(cmds);
        }
    }
    free_tokens(rd_tokens);
}